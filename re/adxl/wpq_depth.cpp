// wpq_depth: measure the depth of a memory controller's write pending queue (WPQ).
//
// All writes go to different rows of ONE bank. Each write then needs a full row
// cycle, so the bank drains slowly and the queue of its pseudo-channel fills up.
//
//   Part 1, timing:   write a burst of n lines, then sfence, and time it. Short
//                     bursts are fast because buffers absorb them. When all are
//                     full, each further line costs one row cycle s. The path
//                     holds n - T(n) / s writes: the WPQ plus the buffers in
//                     front of it. This is an upper bound for the WPQ alone.
//   Part 2, counters: write without pause and count the cycles in which the WPQ
//                     holds at least N entries, for N = 1, 2, 3... The count
//                     drops to zero above the real depth.
//
// Rows of one bank are found by timing (row conflicts), so physical addresses
// and root are not needed. The counters need perf_event_paranoid <= 0 or root.
//
// Build: make wpq_depth
// DDR5:  numactl -N 2 -m 2 build/wpq_depth -u uncore_imc -F 8,9,20 -c 16 -o ddr5.csv
// HBM:   numactl -N 0 -m 4 build/wpq_depth -u uncore_hbm -F 8,9,10 -c 4  -o hbm2e.csv
//
// -F lists address bits below 21 that change the bank functions which also use
// bits above 20. The defaults fit the Xeon Max 9462.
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
static const u64 kActAll = 0xff02;                 // ACT_COUNT.ALL

static void die(const std::string& m) { fprintf(stderr, "error: %s\n", m.c_str()); exit(1); }

static double median(std::vector<double> v) {
    if (v.empty()) return 0;
    std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
    return v[v.size() / 2];
}

static void pin(int cpu) {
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
static char* allocate(size_t bytes) {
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
static double pair_latency(char* a, char* b) {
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

__attribute__((target("avx512f"), noinline))
static u64 burst(const std::vector<char*>& rows, size_t first, size_t n) {
    unsigned aux;
    _mm_mfence();
    _mm_lfence();
    const u64 t0 = __rdtsc();
    for (size_t i = 0; i < n; ++i) write_line(rows[(first + i) % rows.size()]);
    _mm_sfence();
    return __rdtscp(&aux) - t0;
}

__attribute__((target("avx512f"), noinline))
static void write_all(const std::vector<char*>& rows) {
    for (char* p : rows) write_line(p);
}

// Return one line in each of `want` rows that share a bank with the first page.
static std::vector<char*> find_bank_rows(char* mem, size_t bytes, const std::vector<int>& flips, size_t want) {
    const size_t pages = bytes / kPage, combos = 1UL << flips.size();
    std::vector<size_t> order(pages);
    for (size_t i = 0; i < pages; ++i) order[i] = i;
    std::mt19937_64 rng(1);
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

// ---- uncore counters ---------------------------------------------------------

struct Unit { std::string name; int type; int cpu; };

static std::vector<Unit> find_units(const std::string& prefix) {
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

static int open_counter(const Unit& u, u64 config) {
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
static std::vector<double> rates(const std::vector<std::pair<Unit, u64>>& events, int ms) {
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

// ---- main --------------------------------------------------------------------

static std::vector<int> parse_list(const char* s) {
    std::vector<int> v;
    std::stringstream ss(s);
    std::string t;
    while (std::getline(ss, t, ',')) v.push_back(atoi(t.c_str()));
    return v;
}

int main(int argc, char** argv) {
    std::string prefix = "uncore_imc", csv;
    std::vector<int> flips = {8, 9, 20};
    int cpu = -1, max_n = 96, max_burst = 1024, reps = 100, ms = 20, threads = 1, c;
    size_t gb = 4, want = 1536;
    while ((c = getopt(argc, argv, "u:F:c:n:b:r:t:T:g:k:o:h")) != -1) {
        switch (c) {
        case 'u': prefix = optarg; break;
        case 'F': flips = parse_list(optarg); break;
        case 'c': cpu = atoi(optarg); break;
        case 'n': max_n = atoi(optarg); break;
        case 'b': max_burst = atoi(optarg); break;
        case 'r': reps = atoi(optarg); break;
        case 't': ms = atoi(optarg); break;
        case 'T': threads = atoi(optarg); break;
        case 'g': gb = strtoul(optarg, 0, 0); break;
        case 'k': want = strtoul(optarg, 0, 0); break;
        case 'o': csv = optarg; break;
        default:
            printf("usage: %s [-u uncore_imc|uncore_hbm] [-F bits=8,9,20] [-c cpu] [-n max_depth=96]\n"
                   "       [-b max_burst=1024] [-r bursts=100] [-t ms_per_counter=20] [-T threads=1] [-g GB=4] [-k rows=1536] [-o out.csv]\n", argv[0]);
            return c == 'h' ? 0 : 1;
        }
    }
    if (!__builtin_cpu_supports("avx512f")) die("this CPU has no AVX-512");
    if (max_n < 16 || max_n > 255 || max_burst < 256 || reps < 1 || ms < 1 || threads < 1 || !gb || !want) die("bad option value");
    for (int b : flips) if (b < 6 || b > 20) die("-F bits must be 6 to 20");
    if (cpu < 0) cpu = sched_getcpu();
    pin(cpu);

    const size_t bytes = gb << 30;
    char* mem = allocate(bytes);

    const std::vector<char*> rows = find_bank_rows(mem, bytes, flips, want);
    printf("rows found in one bank: %zu\n", rows.size());
    if (rows.size() < size_t(max_n) * 4) die("too few rows; raise -g");
    if (size_t(max_burst) > rows.size() * 3 / 4) {
        max_burst = int(rows.size() * 3 / 4) / 16 * 16;
        printf("longest burst reduced to %d; raise -g for more rows\n", max_burst);
    }

    // ---- Part 1: burst timing ----
    const int step = 16;
    std::vector<double> time;                   // time[i] is for a burst of (i + 1) * step lines
    size_t next = 0;
    for (int n = step; n <= max_burst; n += step) {
        std::vector<double> t;
        for (int r = 0; r < reps; ++r) {
            spin(u64(n) * 400 + 20000);         // let the queues drain
            t.push_back(double(burst(rows, next, n)));
            next = (next + n) % rows.size();
        }
        time.push_back(median(t));
    }
    // Service time: slope of T(n) over the last quarter, where everything is full.
    const size_t last_i = time.size() - 1, from = time.size() * 3 / 4;
    const double service = (time[last_i] - time[from]) / double((last_i - from) * step);
    const double early = (time[3] - time[0]) / (3 * step);
    std::vector<double> held;
    for (size_t i = from; i <= last_i; ++i) held.push_back(double(i + 1) * step - time[i] / service);
    printf("\nPart 1, timing: %.0f cycles per write in short bursts, %.0f in long bursts\n", early, service);
    if (service < 3 * early) printf("  bursts never stalled; raise -b\n");
    else printf("  writes held by the whole path (WPQ and buffers in front of it): %.0f\n", median(held));
    printf("  %6s %10s\n", "burst", "cycles");
    for (size_t i = 3; i < time.size(); i += 4) printf("  %6zu %10.0f\n", (i + 1) * step, time[i]);

    // ---- Part 2: queue occupancy counters ----
    std::atomic<bool> stop(false);
    std::vector<std::thread> writers;
    for (int i = 0; i < threads; ++i)
        writers.emplace_back([&, i] {
            pin(cpu + i);
            std::vector<char*> mine;            // threads never write the same line
            for (size_t k = i; k < rows.size(); k += threads) mine.push_back(rows[k]);
            while (!stop.load(std::memory_order_relaxed)) write_all(mine);
        });
    usleep(20000);

    // Find the controller and pseudo-channel that receive the writes.
    const std::vector<Unit> units = find_units(prefix);
    std::vector<std::pair<Unit, u64>> all;
    for (const Unit& u : units) for (u64 e : kInserts) all.push_back({u, e});
    const std::vector<double> ins = rates(all, 50);
    const size_t hot = std::max_element(ins.begin(), ins.end()) - ins.begin();
    double total = 0;
    for (double x : ins) total += x;
    const Unit unit = units[hot / 2];
    const int pch = int(hot % 2);

    const std::vector<double> s = rates({{unit, kOccupancy[pch]}, {unit, kDclk}, {unit, kActAll}, {unit, kInserts[pch]}}, 100);
    const double hclk = rates({{unit, kHclk}}, 50)[0];
    printf("\nPart 2, counters: %s pseudo-channel %d gets %.0f%% of all WPQ inserts\n", unit.name.c_str(), pch, 100 * ins[hot] / total);
    printf("  write rate %.2f GB/s, %.2f activates per line\n", ins[hot] * 64 / 1e9, s[3] > 0 ? s[2] / s[3] : 0);
    printf("  clocks: DCLK %.0f MHz, HCLK %.0f MHz\n", s[1] / 1e6, hclk / 1e6);
    printf("  average occupancy: %.1f per HCLK, %.1f per DCLK\n", s[0] / hclk, s[0] / s[1]);

    std::vector<double> share(max_n + 1);
    for (int n = 1; n <= max_n; ++n)
        share[n] = rates({{unit, kOccupancy[pch] | u64(n) << 24}}, ms)[0] / hclk;
    stop = true;
    for (auto& w : writers) w.join();

    int half = 0, last = 0;
    for (int n = 1; n <= max_n; ++n) {
        if (share[n] > share[1] / 2) half = n;
        if (share[n] > 1e-6) last = n;
    }
    printf("  %6s %s\n", ">= N", "share of cycles");
    for (int n = 1; n <= max_n; ++n)
        if (n == 1 || n % 8 == 0 || (n >= half - 3 && n <= last + 2)) printf("  %6d %9.4f%%\n", n, 100 * share[n]);
    printf("  highest occupancy seen: %d entries; reached at least half of the time: %d%s\n", last, half,
           last == max_n ? "  (limited by -n; raise it)" : "");

    if (!csv.empty()) {
        FILE* f = fopen(csv.c_str(), "w");
        if (!f) die("cannot write " + csv);
        fprintf(f, "test,n,value\n");
        for (size_t i = 0; i < time.size(); ++i) fprintf(f, "burst_cycles,%zu,%.0f\n", (i + 1) * step, time[i]);
        for (int n = 1; n <= max_n; ++n) fprintf(f, "share_of_cycles_wpq_at_least_n,%d,%.6f\n", n, share[n]);
        fclose(f);
    }
    return 0;
}
