// Shared by tests 14-18: writers that can be paced, stopped and counted, and a victim core that
// reads places that have nothing to do with the flooded bank.
#ifndef VICTIM_H
#define VICTIM_H
#include <numaif.h>
#include "../10-core-to-wpq/cha.h"

static const std::vector<int> kLoadCpus = {1, 2, 3, 5, 6, 7, 33, 34};   // the victim is on CPU 4; CPU 0 is free for a monitor
#ifdef DDR5
static const int kOtherNode = 4;
static const char* const kOtherMemory = "HBM2e", *const kThisMemory = "DDR5";
#else
static const int kOtherNode = 0;
static const char* const kOtherMemory = "DDR5", *const kThisMemory = "HBM2e";
#endif

static inline Lines every(const Lines& x, size_t i, size_t n) { Lines r; for (; i < x.size(); i += n) r.push_back(x[i]); return r; }
static inline double total(const std::vector<double>& v) { double s = 0; for (double x : v) s += x; return s; }

static inline char* memory_of_node(int node, size_t bytes) {
    void* p = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_HUGETLB | (21 << 26), -1, 0);
    unsigned long mask = 1UL << node;
    if (p == MAP_FAILED || syscall(SYS_mbind, p, bytes, MPOL_BIND, &mask, 64, 0)) die("no huge pages on node " + std::to_string(node));
    memset(p, 1, bytes);
    return static_cast<char*>(p);
}

// Lines of the first `banks` banks, all columns, in random order: almost every write needs a new row.
static inline Lines random_lines(const Lab& lab, int banks, int seed = 1) {
    Lines l;
    for (size_t r = 0; r < lab.rows.size(); ++r) for (int b = 0; b < banks; ++b) for (int c = 0; c < 16; ++c) l.push_back(lab.at(r, b, c));
    std::mt19937_64 rng(seed);
    std::shuffle(l.begin(), l.end(), rng);
    return l;
}

// One writer thread. gap: cycles between writes (0: as fast as possible). hold: wait while it is true.
struct alignas(64) Writer {
    std::atomic<bool> stop{false};
    std::atomic<bool>* hold = nullptr;
    std::atomic<u64> written{0};
    Lines lines;
    double gap = 0;
    double limit = 0, pause = 0, drain = 0;         // stop for `pause` cycles at a backlog of `limit` writes; the bank takes one per `drain` cycles
    int cpu = 0;
    std::thread thread;
    __attribute__((target("avx512f"), noinline)) void run() {
        pin(cpu);
        size_t i = 0;
        u64 n = 0;
        double next = double(__rdtsc()), backlog = 0, last = next;
        while (!stop.load(std::memory_order_relaxed)) {
            if (hold) while (hold->load(std::memory_order_relaxed) && !stop) _mm_pause();
            if (gap > 0) {
                while (double(__rdtsc()) < next) _mm_pause();
                next = std::max(next + gap, double(__rdtsc()) - 2000);
            }
            if (limit > 0) {                        // the writer models the queue of its bank
                double now = double(__rdtsc());
                backlog = std::max(0., backlog - (now - last) / drain);
                last = now;
                if (backlog >= limit) { spin(u64(pause)); continue; }
                ++backlog;
            }
            write_line(lines[i]);
            if (++i == lines.size()) i = 0;
            written.store(++n, std::memory_order_relaxed);
        }
        _mm_sfence();
    }
    void start(int on, Lines l, double cycles, std::atomic<bool>* h = nullptr) { cpu = on; lines = std::move(l); gap = cycles; hold = h; thread = std::thread(&Writer::run, this); }
    ~Writer() { stop = true; if (thread.joinable()) thread.join(); }
};

// The victim: one core, 32 reads at a time.
struct Victim {
    struct Target { std::string name; Lines lines; bool l3; };
    std::vector<Target> targets;
    double ghz;
    Victim(const Lab& lab, double g) : ghz(g) {
        std::mt19937_64 rng(3);
        char* cached = memory_of_node(0, 8UL << 20), *other = memory_of_node(kOtherNode, 256UL << 20);
        Lines x;
        for (size_t i = 0; i < (8UL << 20) / 64; ++i) x.push_back(cached + 64 * i);
        std::shuffle(x.begin(), x.end(), rng);
        targets.push_back({"L3 hit", x, true});
        x.clear();
        for (int i = 0; i < 8000; ++i) x.push_back(other + (rng() % (4UL << 20)) * 64);
        targets.push_back({kOtherMemory, x, false});
        x.clear();
        for (size_t i = 0; i < 8000; ++i) x.push_back(flip(lab.at(rng() % lab.rows.size(), rng() % 32, rng() % 16), kOtherChannel));
        targets.push_back({std::string(kThisMemory) + ", other channel", x, false});
        for (int pass = 0; pass < 3; ++pass) for (const Target& t : targets) rate(t);     // the first readings are too low: cold L3
    }
    // Reads per us: median of 7 windows of 4 ms
    double rate(const Target& t) const {
        pin(kProbeCpu);
        const Lines& y = t.lines;
        if (t.l3) for (int pass = 0; pass < 2; ++pass) for (char* p : y) (void)*(volatile char*)p;
        std::vector<double> r;
        size_t i = 0;
        for (int w = 0; w < 7; ++w) {
            const u64 t0 = __rdtsc(), end = t0 + u64(4e6 * ghz);
            u64 done = 0;
            for (; __rdtsc() < end; i = (i + 32) % (y.size() - 32), done += 32) {
                for (size_t k = 0; k < 32; ++k) (void)*(volatile char*)y[i + k];
                if (!t.l3) for (size_t k = 0; k < 32; ++k) _mm_clflush(y[i + k]);
            }
            r.push_back(done / ((__rdtsc() - t0) / ghz / 1e3));
        }
        return median(r);
    }
    std::vector<double> rates_of_all() const { std::vector<double> r; for (const Target& t : targets) r.push_back(rate(t)); return r; }
};

// State of the queues, averages
struct Queues { double wpq, tor, ingress, gbps, rows_per_us; };
static inline Queues queues(const Lab& lab, const Chas& chas) {
    Queues q;
    const std::vector<double> m = rates({{lab.unit, kOccupancy[lab.pch]}, {lab.unit, kHclk}, {lab.unit, kInserts[lab.pch]}, {lab.unit, kActAll}}, 10);
    q.wpq = m[0] / m[1];
    q.gbps = m[2] * 64e-9;
    q.rows_per_us = m[3] * 1e-6;
    q.tor = total(chas.average(kTorCores));
    q.ingress = total(chas.average(kIngress));
    return q;
}
// Cycles between the writes of one thread, for a rate in GB/s
static inline double gap_for(double gbps, double ghz) { return 64 / gbps * ghz; }
#endif
