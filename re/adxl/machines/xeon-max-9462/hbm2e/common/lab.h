// Shared by the controller tests (HBM2e; DDR5 with -DDDR5): memory of one
// pseudo-channel (HBM2e) or sub-channel (DDR5, called pch here too), load
// generators and latency probes. See wpq_common.h for the uncore counters.
#ifndef LAB_H
#define LAB_H
#include "../../../../wpq_common.h"

static const u64 kReadCas = 0xcf05, kPreRead[2] = {0x0103, 0x1003}, kPreIdle[2] = {0x0803, 0x8003};
// Not in the Intel event list for this CPU. Same code as DRAM_REFRESH.HIGH on
// earlier Xeons; the measured rate fits the HBM2e refresh rate.
#ifdef DDR5
static const u64 kRefresh[2] = {0x0245, 0x1045};
#else
static const u64 kRefresh[2] = {0x0445, 0x2045};
#endif

// What differs between the two memories. A line is two read or write commands on
// HBM2e and one on DDR5.
#ifdef DDR5
static const char* const kUnits = "uncore_imc";
// Refreshes per round: 4 ranks x 4 same-bank refreshes (one bank of each bank group).
static const int kLineCommands = 1, kQueue = 40, kRefreshGroups = 16, kMarkFrom = 16;
#ifndef LAB_GB
#define LAB_GB 8
#endif
static const size_t kBytes = size_t(LAB_GB) << 30;
static const std::vector<int> kFlips = {8, 9, 20};
#else
static const char* const kUnits = "uncore_hbm";
static const int kLineCommands = 2, kQueue = 64, kRefreshGroups = 32, kMarkFrom = 52;
static const size_t kBytes = 4UL << 30;
static const std::vector<int> kFlips = {8, 9, 10};
#endif
static const double kCommandBytes = 64.0 / kLineCommands;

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
#ifdef DDR5
// 32 of the 128 banks: bank group bits 0 and 1, DIMM and rank here. Bit 4 of the
// index selects a second set of pages, because its address bits are above a page.
static inline size_t bank_mask(size_t b) {
    static const std::vector<size_t> g = {bits({9}), bits({20}), bits({16}), bits({15})};
    return spread(b, g);
}
static inline size_t column_mask(size_t c) {    // 16 of the 128 lines of one row
    static const std::vector<size_t> g = {bits({7}), bits({10}), bits({11}), bits({12})};
    return spread(c, g);
}
#else
static inline size_t bank_mask(size_t b) {      // the 32 banks of one pseudo-channel
    static const std::vector<size_t> g = {bits({12}), bits({8, 14}), bits({9, 15}), bits({17}), bits({18})};
    return spread(b, g);
}
static inline size_t column_mask(size_t c) {    // the 16 lines of one row
    static const std::vector<size_t> g = {bits({7}), bits({11}), bits({13}), bits({10, 16})};
    return spread(c, g);
}
#endif

// Row r of the reference bank; all rows are in one bank of one pseudo-channel.
// Hidden per-bank read counter that follows reads of these lines (0: none). It is
// 0xb0 + 2 * rank (+ 1 for PCH1), umask 0x40 + bank (0x80 + bank for PCH1). Writes: + 8.
__attribute__((unused)) static u64 bank_counter(const Unit& u, int pch, const Lines& lines) {
    std::atomic<bool> stop(false);
    std::thread t([&] {
        for (size_t i = 0; !stop; i = (i + 1) % lines.size()) { (void)*(volatile char*)lines[i]; _mm_clflush(lines[i]); _mm_mfence(); }
    });
    usleep(300);
    u64 best = 0;
    double top = 1e6;
    for (int rank = 0; rank < 4; ++rank)
        for (int b = 0; b < 32; b += 4) {
            std::vector<std::pair<Unit, u64>> e;
            for (int k = 0; k < 4; ++k) e.push_back({u, u64(0xb0 + 2 * rank + pch) | u64((pch ? 0x80 : 0x40) + b + k) << 8});
            const std::vector<double> r = rates(e, 1);
            for (int k = 0; k < 4; ++k) if (r[k] > top) { top = r[k]; best = e[k].second; }
        }
    stop = true;
    t.join();
    return best;
}

#ifdef DDR5
// Timing cannot separate two banks that differ only in BA1. Keep the pages of one
// physical bank, found with the per-bank counter, and use 4 rows of each page.
static inline Lines one_physical_bank(const Unit& u, int pch, const Lines& pages, size_t want) {
    const u64 code = bank_counter(u, pch, {pages[0], flip(pages[0], 1UL << 17)});
    if (!code) die("no per-bank counter reacts");
    Lines rows;
    size_t kept = 0;
    for (char* p : pages) {
        std::atomic<bool> stop(false);
        std::thread t([&] { while (!stop) { (void)*(volatile char*)p; _mm_clflush(p); _mm_mfence(); } });
        const double r = rates({{u, code}}, 1)[0];
        stop = true;
        t.join();
        if (r < 1e6) continue;
        ++kept;
        for (size_t k = 0; k < 4; ++k) rows.push_back(flip(p, k << 17));
    }
    printf("%zu of %zu pages are in the same physical bank (counter 0x%02x, umask 0x%02x)\n", kept, pages.size(), int(code & 255), int(code >> 8));
    if (rows.size() < want) die("too few rows in one physical bank");
    std::mt19937_64 rng(11);
    std::shuffle(rows.begin(), rows.end(), rng);
    rows.resize(want);
    return rows;
}
#endif

struct Lab {
    Lines rows;
    Lines more;                             // DDR5: the same for a bank in other pages
    Unit unit;
    int pch;
    bool b_high(size_t bank) const { return !more.empty() && (bank & 16); }
    char* at(size_t row, size_t bank, size_t column = 0) const { return flip((b_high(bank) ? more : rows)[row], bank_mask(bank) ^ column_mask(column)); }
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
    Lab lab;
    char* mem = allocate(kBytes);
#ifdef DDR5
    const size_t find = want * 3 / 4;               // pages; half of them are in the other BA1 bank
#else
    const size_t find = want;
#endif
    lab.rows = find_bank_rows(mem, kBytes, kFlips, find);
    if (lab.rows.size() < find) die("too few rows found");
    // Find the counter unit: write to the bank and look for the inserts.
    const std::vector<Unit> units = find_units(kUnits);
    std::vector<std::pair<Unit, u64>> all;
    for (const Unit& u : units) for (u64 e : kInserts) all.push_back({u, e});
    auto inserts_of = [&](const Lines& rows) {
        std::atomic<bool> stop(false);
        std::thread t([&] {
            pin(cpu);
            for (size_t i = 0; !stop; i = (i + 1) % rows.size()) write_line(rows[i]);
            _mm_sfence();
        });
        const std::vector<double> r = rates(all, 30);
        stop = true;
        t.join();
        return r;
    };
    const std::vector<double> ins = inserts_of(lab.rows);
    const size_t hot = std::max_element(ins.begin(), ins.end()) - ins.begin();
    double total = 0;
    for (double x : ins) total += x;
    if (ins[hot] < 0.8 * total) die("the writes do not go to one pseudo-channel");
    lab.unit = units[hot / 2];
    lab.pch = int(hot % 2);
    printf("%zu rows in one bank; %s pseudo-channel %d gets %.0f%% of the test writes\n", lab.rows.size(),
           lab.unit.name.c_str(), lab.pch, 100 * ins[hot] / total);
#ifdef DDR5
    // A second bank whose pages differ: no page offset makes it conflict with the first.
    for (int seed = 2; lab.more.empty(); ++seed) {
        if (seed > 40) die("no second bank found");
        std::vector<size_t> order(kBytes / kPage);
        for (size_t i = 0; i < order.size(); ++i) order[i] = i;
        std::mt19937_64 rng(seed);
        std::shuffle(order.begin(), order.end(), rng);
        char* anchor = mem + order[0] * kPage;
        const double same = pair_latency(lab.rows[0], lab.rows[1]);
        double worst = 0;
        for (size_t c = 0; c < 8; ++c) worst = std::max(worst, pair_latency(lab.rows[0], flip(anchor, (c & 1) << 8 | (c >> 1 & 1) << 9 | (c >> 2 & 1) << 20)));
        if (worst > 0.93 * same) continue;
        lab.more = find_bank_rows(mem, kBytes, kFlips, find, seed);
        if (lab.more.size() < find) die("too few rows found in the second bank");
        std::vector<double> x = inserts_of(lab.more);
        if (size_t(std::max_element(x.begin(), x.end()) - x.begin()) != hot) {
            for (char*& p : lab.more) p = flip(p, kOtherChannel);
            x = inserts_of(lab.more);
        }
        if (size_t(std::max_element(x.begin(), x.end()) - x.begin()) != hot) die("the second bank is not in the same sub-channel");
    }
    lab.rows = one_physical_bank(lab.unit, lab.pch, lab.rows, want);
    lab.more = one_physical_bank(lab.unit, lab.pch, lab.more, want);
#endif
    const std::vector<double> quiet = rates({{lab.unit, 0xff05}}, 200);
    printf("traffic of other programs on this channel: %.3f GB/s\n", quiet[0] * kCommandBytes * 1e-9);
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
