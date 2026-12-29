// Shared by the HBM2e controller tests: memory of one pseudo-channel, load
// generators and latency probes. See wpq_common.h for the uncore counters.
#ifndef LAB_H
#define LAB_H
#include "../../../../wpq_common.h"

static const u64 kReadCas = 0xcf05, kPreRead[2] = {0x0103, 0x1003}, kPreIdle[2] = {0x0803, 0x8003};
// Not in the Intel event list for this CPU. Same code as DRAM_REFRESH.HIGH on
// earlier Xeons; the measured rate fits the HBM2e refresh rate.
static const u64 kRefresh[2] = {0x0445, 0x2045};

static const size_t kOtherPch = 1UL << 6, kOtherChannel = 1UL << 8;
typedef std::vector<char*> Lines;

static inline size_t bits(std::initializer_list<int> l) { size_t m = 0; for (int b : l) m |= 1UL << b; return m; }
static inline char* flip(char* p, size_t mask) { return reinterpret_cast<char*>(uintptr_t(p) ^ mask); }

// Index i -> address bits, one group of bits per bit of i.
static inline size_t spread(size_t i, const std::vector<size_t>& groups) {
    size_t m = 0;
    for (size_t k = 0; k < groups.size(); ++k) if (i >> k & 1) m ^= groups[k];
    return m;
}
static inline size_t bank_mask(size_t b) {      // the 32 banks of one pseudo-channel
    static const std::vector<size_t> g = {bits({12}), bits({8, 14}), bits({9, 15}), bits({17}), bits({18})};
    return spread(b, g);
}
static inline size_t column_mask(size_t c) {    // the 16 lines of one row
    static const std::vector<size_t> g = {bits({7}), bits({11}), bits({13}), bits({10, 16})};
    return spread(c, g);
}

// Row r of the reference bank; all rows are in one bank of one pseudo-channel.
struct Lab {
    Lines rows;
    Unit unit;
    int pch;
    char* at(size_t row, size_t bank, size_t column = 0) const { return flip(rows[row], bank_mask(bank) ^ column_mask(column)); }
    // Lines of rows r with r % parts == part, in all banks, shuffled.
    Lines lines(size_t part, size_t parts, size_t extra = 0) const {
        Lines l;
        for (size_t r = part; r < rows.size(); r += parts)
            for (size_t b = 0; b < 32; ++b) l.push_back(flip(at(r, b), extra));
        std::mt19937_64 rng(part + 7);
        std::shuffle(l.begin(), l.end(), rng);
        return l;
    }
};

__attribute__((target("avx512f"))) static inline Lab make_lab(int cpu, size_t want = 512) {
    pin(cpu);
    const size_t bytes = 4UL << 30;
    Lab lab;
    lab.rows = find_bank_rows(allocate(bytes), bytes, {8, 9, 10}, want);
    if (lab.rows.size() < want) die("too few rows found");
    // Find the counter unit: write to the bank and look for the inserts.
    const std::vector<Unit> units = find_units("uncore_hbm");
    std::atomic<bool> stop(false);
    std::thread t([&] {
        pin(cpu);
        for (size_t i = 0; !stop; i = (i + 1) % lab.rows.size()) write_line(lab.rows[i]);
        _mm_sfence();
    });
    std::vector<std::pair<Unit, u64>> all;
    for (const Unit& u : units) for (u64 e : kInserts) all.push_back({u, e});
    const std::vector<double> ins = rates(all, 30);
    stop = true;
    t.join();
    const size_t hot = std::max_element(ins.begin(), ins.end()) - ins.begin();
    double total = 0;
    for (double x : ins) total += x;
    if (ins[hot] < 0.8 * total) die("the writes do not go to one pseudo-channel");
    lab.unit = units[hot / 2];
    lab.pch = int(hot % 2);
    printf("%zu rows in one bank; %s pseudo-channel %d gets %.0f%% of the test writes\n", lab.rows.size(),
           lab.unit.name.c_str(), lab.pch, 100 * ins[hot] / total);
    return lab;
}

// ---- load generators ----------------------------------------------------------

struct Load {                               // controls one group of threads
    std::atomic<bool> stop{false};
    std::atomic<int> gap{-1};               // cycles between writes, < 0: no writes
    std::atomic<int> readers{0};            // active readers
    std::vector<std::thread> threads;
    ~Load() { stop = true; for (auto& t : threads) t.join(); }
};

__attribute__((target("avx512f"), noinline, unused)) static void writer(Load& load, int cpu, Lines lines) {
    pin(cpu);
    size_t i = 0;
    u64 next = __rdtsc();
    while (!load.stop.load(std::memory_order_relaxed)) {
        const int gap = load.gap.load(std::memory_order_relaxed);
        if (gap < 0) { usleep(200); next = __rdtsc(); continue; }
        while (__rdtsc() < next) _mm_pause();
        const u64 now = __rdtsc();
        next = std::max<u64>(next + gap, now - 2000);
        write_line(lines[i]);
        if (gap >= 2000) _mm_sfence();          // rare writes must not wait in the core
        if (++i == lines.size()) i = 0;
    }
    _mm_sfence();
}

// Random row-miss reads with many requests in flight.
__attribute__((target("clflushopt"), noinline, unused)) static void reader(Load& load, int id, int cpu, Lines lines) {
    pin(cpu);
    const size_t batch = 32, n = lines.size();
    size_t i = 0;
    while (!load.stop.load(std::memory_order_relaxed)) {
        if (id >= load.readers.load(std::memory_order_relaxed)) { usleep(200); continue; }
        for (size_t k = 0; k < batch; ++k) (void)*(volatile char*)lines[(i + k) % n];
        for (size_t k = 0; k < batch; ++k) _mm_clflushopt(lines[(i + n - 4 * batch + k) % n]);
        i = (i + batch) % n;
    }
}

// ---- probes -------------------------------------------------------------------

static inline unsigned timed_load(char* p) {
    unsigned aux;
    _mm_lfence();
    const u64 t0 = __rdtsc();
    _mm_lfence();
    (void)*(volatile char*)p;
    const u64 t1 = __rdtscp(&aux);
    _mm_lfence();
    return unsigned(t1 - t0);
}

struct Sample { u64 when; unsigned cycles; };

// One read at a time, back to back, from the calling thread.
__attribute__((target("clflushopt"), noinline, unused)) static std::vector<Sample> probe(const Lines& lines, size_t count) {
    std::vector<Sample> s(count);
    const size_t n = lines.size();
    for (char* p : lines) _mm_clflushopt(p);
    _mm_mfence();
    for (size_t i = 0; i < count; ++i) {
        s[i].when = __rdtsc();
        s[i].cycles = timed_load(lines[i % n]);
        _mm_clflushopt(lines[(i + n / 2) % n]);     // flushed long before its next use
        _mm_clflushopt(lines[i % n]);
    }
    return s;
}

static inline double tsc_ghz() {
    timespec a, b;
    clock_gettime(CLOCK_MONOTONIC, &a);
    const u64 t0 = __rdtsc();
    usleep(50000);
    const u64 t1 = __rdtsc();
    clock_gettime(CLOCK_MONOTONIC, &b);
    return double(t1 - t0) / ((b.tv_sec - a.tv_sec) * 1e9 + (b.tv_nsec - a.tv_nsec));
}

static inline double quantile(std::vector<double>& sorted, double q) { return sorted[size_t(q * (sorted.size() - 1))]; }
static inline FILE* open_csv(const std::string& p) { FILE* f = fopen(p.c_str(), "w"); if (!f) die("cannot write " + p); return f; }

// CPUs of the test: one probe, two writers, eleven readers on the cores of node 0.
// The probe's hyperthread (36) is not used.
static const int kProbeCpu = 4, kWriterCpu[2] = {1, 33};
static const std::vector<int> kReaderCpus = {0, 2, 3, 5, 6, 7, 32, 34, 35, 37, 38, 39};
#endif
