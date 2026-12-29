// Shared by wpq_depth.cpp and wpq_watermark.cpp: memory setup, search for rows
// of one bank, and uncore counters.
#ifndef WPQ_COMMON_H
#define WPQ_COMMON_H

#include <immintrin.h>
#include <linux/perf_event.h>
#include <sched.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <x86intrin.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

typedef uint64_t u64;
static const size_t kPage = 2UL << 20;

// Uncore events of 4th generation Xeon Scalable / Xeon Max (event | umask << 8).
static const u64 kInserts[2] = {0x0120, 0x0220};   // WPQ_INSERTS.PCH0 / PCH1
static const u64 kOccupancy[2] = {0x82, 0x83};     // WPQ_OCCUPANCY_PCH0 / PCH1
static const u64 kDclk = 0x0101;                   // CLOCKTICKS (DRAM clock)
static const u64 kHclk = 0x0001;                   // HCLOCKTICKS (controller clock)
static const u64 kReadInserts[2] = {0x0110, 0x0210}; // RPQ_INSERTS.PCH0 / PCH1
static const u64 kReadOccupancy[2] = {0x80, 0x81};  // RPQ_OCCUPANCY_PCH0 / PCH1
static const u64 kEdge = 1u << 18;                 // count rising edges, not cycles
static const u64 kActAll = 0xff02;                 // ACT_COUNT.ALL

static inline void die(const std::string& m) { fprintf(stderr, "error: %s\n", m.c_str()); exit(1); }

static inline double median(std::vector<double> v) {
    if (v.empty()) return 0;
    std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
    return v[v.size() / 2];
}

static inline void pin(int cpu) {
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(cpu, &set);
    if (sched_setaffinity(0, sizeof set, &set)) die("cannot pin to cpu " + std::to_string(cpu));
}

static inline void spin(u64 cycles) {
    const u64 end = __rdtsc() + cycles;
    while (__rdtsc() < end) _mm_pause();
}

// Allocate 2 MB pages: reserved huge pages if there are enough, otherwise
// transparent huge pages. Every page is touched.
static inline char* allocate(size_t bytes) {
    void* p = mmap(nullptr, bytes, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_HUGETLB | (21 << 26) | MAP_POPULATE, -1, 0);
    if (p != MAP_FAILED) {
        printf("memory: %zu GB in reserved 2 MB pages\n", bytes >> 30);
        return static_cast<char*>(p);
    }
    p = mmap(nullptr, bytes + kPage, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) die("cannot allocate memory");
    char* mem = reinterpret_cast<char*>((uintptr_t(p) + kPage - 1) & ~uintptr_t(kPage - 1));
    madvise(mem, bytes, MADV_HUGEPAGE);
    for (size_t o = 0; o < bytes; o += 4096) mem[o] = 1;

    std::ifstream smaps("/proc/self/smaps_rollup");
    std::string word;
    size_t huge_kb = 0;
    while (smaps >> word) if (word == "AnonHugePages:") smaps >> huge_kb;
    if (huge_kb < (bytes >> 10)) die("the kernel did not provide enough 2 MB pages; reserve huge pages");
    printf("memory: %zu GB in transparent 2 MB pages\n", bytes >> 30);
    return mem;
}

// ---- memory accesses ---------------------------------------------------------

// Time alternating loads from a and b. Two rows of one bank give the largest time.
static inline double pair_latency(char* a, char* b) {
    double best = 1e18;
    unsigned aux;
    for (int r = 0; r < 5; ++r) {
        const int inner = 60;
        const u64 t0 = __rdtscp(&aux);
        _mm_lfence();
        for (int i = 0; i < inner; ++i) {
            (void)*(volatile char*)a;
            (void)*(volatile char*)b;
            _mm_clflush(a);
            _mm_clflush(b);
            _mm_mfence();
        }
        best = std::min(best, double(__rdtscp(&aux) - t0) / inner);
    }
    return best;
}

// Write one full line without reading it first.
__attribute__((target("avx512f"))) static inline void write_line(char* p) {
    _mm512_stream_si512(reinterpret_cast<__m512i*>(p), _mm512_set1_epi64(0x5a5a5a5a5a5a5a5aLL));
}

// Return one line in each of `want` rows that share a bank with the first page.
static inline std::vector<char*> find_bank_rows(char* mem, size_t bytes, const std::vector<int>& flips, size_t want, int seed = 1) {
    const size_t pages = bytes / kPage, combos = 1UL << flips.size();
    std::vector<size_t> order(pages);
    for (size_t i = 0; i < pages; ++i) order[i] = i;
    std::mt19937_64 rng(seed);
    std::shuffle(order.begin(), order.end(), rng);
    char* anchor = mem + order[0] * kPage;

    auto candidate = [&](size_t page, size_t combo) {
        size_t off = 0;
        for (size_t i = 0; i < flips.size(); ++i)
            if (combo >> i & 1) off ^= 1UL << flips[i];
        return mem + page * kPage + off;
    };

    // Learn the conflict threshold from the first pages.
    std::vector<double> lat;
    for (size_t i = 1; i < std::min<size_t>(pages, 257); ++i)
        for (size_t c = 0; c < combos; ++c) lat.push_back(pair_latency(anchor, candidate(order[i], c)));
    std::sort(lat.begin(), lat.end());
    const double typical = lat[lat.size() / 2], slow = lat[size_t(lat.size() * 0.99)];
    const double threshold = (typical + slow) / 2;
    printf("row conflicts: typical pair %.0f cycles, same bank about %.0f, threshold %.0f\n", typical, slow, threshold);
    if (slow < typical * 1.1) die("no clear row conflicts; the machine may be too busy, or -F is wrong");

    std::vector<char*> rows(1, anchor);
    for (size_t i = 1; i < pages && rows.size() < want; ++i) {
        char* best = nullptr;
        double best_lat = threshold;
        for (size_t c = 0; c < combos; ++c) {
            const double t = pair_latency(anchor, candidate(order[i], c));
            if (t > best_lat) { best_lat = t; best = candidate(order[i], c); }
        }
        if (best && pair_latency(anchor, best) > threshold) rows.push_back(best);
    }
    return rows;
}

// Counter setting: "at least n entries in use".
static inline u64 at_least(int n) { return u64(n) << 24; }

// ---- uncore counters ---------------------------------------------------------

struct Unit { std::string name; int type; int cpu; };

static inline std::vector<Unit> find_units(const std::string& prefix) {
    std::vector<Unit> units;
    for (int i = 0; i < 256; ++i) {
        const std::string name = prefix + "_" + std::to_string(i), dir = "/sys/bus/event_source/devices/" + name;
        std::ifstream type(dir + "/type"), mask(dir + "/cpumask");
        Unit u{name, 0, 0};
        if (type >> u.type && mask >> u.cpu) units.push_back(u);
    }
    if (units.empty()) die("no " + prefix + "_N counters on this machine");
    return units;
}

static inline int open_counter(const Unit& u, u64 config) {
    perf_event_attr attr;
    memset(&attr, 0, sizeof attr);
    attr.size = sizeof attr;
    attr.type = u.type;
    attr.config = config;
    attr.read_format = PERF_FORMAT_TOTAL_TIME_ENABLED | PERF_FORMAT_TOTAL_TIME_RUNNING;
    const int fd = int(syscall(SYS_perf_event_open, &attr, -1, u.cpu, -1, 0));
    if (fd < 0) die("cannot open a counter on " + u.name + ": " + strerror(errno) + " (try sudo)");
    return fd;
}

// Counter increase per second over `ms` milliseconds, corrected for multiplexing.
static inline std::vector<double> rates(const std::vector<std::pair<Unit, u64>>& events, int ms) {
    std::vector<int> fds;
    for (const auto& e : events) fds.push_back(open_counter(e.first, e.second));
    std::vector<std::vector<u64>> a(fds.size(), std::vector<u64>(3)), b = a;
    for (size_t i = 0; i < fds.size(); ++i) if (read(fds[i], a[i].data(), 24) != 24) die("counter read failed");
    usleep(ms * 1000);
    for (size_t i = 0; i < fds.size(); ++i) if (read(fds[i], b[i].data(), 24) != 24) die("counter read failed");
    std::vector<double> r;
    for (size_t i = 0; i < fds.size(); ++i) {
        const double running = double(b[i][2] - a[i][2]);
        r.push_back(running > 0 ? (b[i][0] - a[i][0]) / running * 1e9 : 0);
        close(fds[i]);
    }
    return r;
}

static inline std::vector<int> parse_list(const char* s) {
    std::vector<int> v;
    std::stringstream ss(s);
    std::string t;
    while (std::getline(ss, t, ',')) v.push_back(atoi(t.c_str()));
    return v;
}

#endif
