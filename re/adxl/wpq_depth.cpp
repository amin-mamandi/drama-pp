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
#include "wpq_common.h"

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
