// wpq_watermark: find the write drain watermarks of a memory controller.
//
// A controller that prefers reads lets writes wait in the write pending queue
// (WPQ). When the queue reaches a high mark, it drains writes until the queue
// falls to a low mark, and then returns to reads.
//
// This test keeps reads pending on one pseudo-channel and adds writes at a
// controlled rate. For every level N it counts, with the WPQ occupancy counter,
//   share: the share of cycles with at least N entries in the queue
//   rises: how often the queue rises from below N to N or more
// Between the marks, each drain cycle passes every level once, so the rises are
// flat there. They fall off below the low mark. At low write rates, drains can also
// start after a fixed time; the time between rises then does not depend on the
// write rate. wpq_watermark_summary.py turns the CSV file into estimates.
//
// Use enough readers to keep the read queue busy (see "reads pending" in the
// output). Otherwise writes drain at once and the queue stays empty.
//
// Physical addresses and root are not needed. The counters need
// perf_event_paranoid <= 0 or root.
//
// Build: make wpq_watermark
// HBM:   numactl -N 0 -m 4 build/wpq_watermark -u uncore_hbm -F 8,9,10
//            -B 12,8+14,9+15,17,18 -c 1,2,3,5,6,7,0,4,34 -G 500,250,180,120,85
//
// -F as in wpq_depth. -B lists the address bits to flip for the other banks of the
// same pseudo-channel; "8+14" flips both bits. -c lists the CPUs: writer first,
// then the readers.
#include "wpq_common.h"

static std::atomic<bool> g_stop(false);
static std::atomic<int> g_gap(0);               // cycles between writes; < 0 pauses the writer
static std::atomic<int> g_readers(0);           // number of active readers

__attribute__((target("avx512f"), noinline))
static void writer(int cpu, const std::vector<char*>& lines) {
    pin(cpu);
    size_t i = 0;
    u64 next = __rdtsc();
    while (!g_stop.load(std::memory_order_relaxed)) {
        const int gap = g_gap.load(std::memory_order_relaxed);
        if (gap < 0) { _mm_pause(); next = __rdtsc(); continue; }
        while (__rdtsc() < next) _mm_pause();
        next = std::max<u64>(next + gap, __rdtsc() > 2000 ? __rdtsc() - 2000 : 0);
        write_line(lines[i]);
        if (++i == lines.size()) i = 0;
    }
    _mm_sfence();
}

__attribute__((target("clflushopt"), noinline))
static void reader(int id, int cpu, const std::vector<char*>& lines) {
    pin(cpu);
    const size_t batch = 32;
    size_t i = 0;
    while (!g_stop.load(std::memory_order_relaxed)) {
        if (id >= g_readers.load(std::memory_order_relaxed)) { _mm_pause(); continue; }
        // Flush lines well behind the current ones, so that the next pass misses.
        for (size_t k = 0; k < batch; ++k) (void)*(volatile char*)lines[(i + k) % lines.size()];
        for (size_t k = 0; k < batch; ++k) _mm_clflushopt(lines[(i + lines.size() - 4 * batch + k) % lines.size()]);
        i = (i + batch) % lines.size();
    }
}

int main(int argc, char** argv) {
    std::string prefix = "uncore_hbm", csv, banks = "12,8+14,9+15,17,18";
    std::vector<int> flips = {8, 9, 10}, cpus = {1, 2, 3, 5, 6}, gaps = {200, 150, 100, 70, 50}, active;
    int max_n = 72, ms = 10, c;
    size_t gb = 4, want = 512;
    while ((c = getopt(argc, argv, "u:F:B:c:G:R:n:t:g:k:o:h")) != -1) {
        switch (c) {
        case 'u': prefix = optarg; break;
        case 'F': flips = parse_list(optarg); break;
        case 'B': banks = optarg; break;
        case 'c': cpus = parse_list(optarg); break;
        case 'G': gaps = parse_list(optarg); break;
        case 'R': active = parse_list(optarg); break;
        case 'n': max_n = atoi(optarg); break;
        case 't': ms = atoi(optarg); break;
        case 'g': gb = strtoul(optarg, 0, 0); break;
        case 'k': want = strtoul(optarg, 0, 0); break;
        case 'o': csv = optarg; break;
        default:
            printf("usage: %s [-u uncore_hbm|uncore_imc] [-F bits=8,9,10] [-B bank_bits=12,8+14,9+15,17,18]\n"
                   "       [-c writer_cpu,reader_cpus...=1,2,3,5,6] [-G cycles_between_writes=200,150,100,70,50]\n"
                   "       [-R active_readers=all] [-n max_level=72] [-t ms_per_counter=10] [-g GB=4] [-k rows=512] [-o out.csv]\n", argv[0]);
            return c == 'h' ? 0 : 1;
        }
    }
    if (!__builtin_cpu_supports("avx512f")) die("this CPU has no AVX-512");
    if (cpus.size() < 2) die("-c needs a writer and at least one reader");
    if (max_n < 8 || max_n > 255 || ms < 1 || !gb) die("bad option value");
    for (int b : flips) if (b < 6 || b > 20) die("-F bits must be 6 to 20");
    std::vector<size_t> masks;
    {
        std::stringstream ss(banks);
        std::string item, bit;
        while (std::getline(ss, item, ',')) {
            std::stringstream is(item);
            size_t m = 0;
            while (std::getline(is, bit, '+')) m |= 1UL << atoi(bit.c_str());
            if (!m || m >= kPage || (m & 63)) die("-B bits must be 6 to 20");
            masks.push_back(m);
        }
    }
    pin(cpus[0]);
    char* mem = allocate(gb << 30);
    const std::vector<char*> rows = find_bank_rows(mem, gb << 30, flips, want);
    printf("rows found in one bank: %zu, banks used: %zu\n", rows.size(), size_t(1) << masks.size());
    if (rows.size() < 128) die("too few rows; raise -g");

    // Writer and readers use different rows, in all banks, in random order.
    const size_t readers = cpus.size() - 1;
    std::vector<std::vector<char*>> lines(readers + 1);
    std::mt19937_64 rng(2);
    for (size_t r = 0; r < rows.size(); ++r)
        for (size_t b = 0; b < size_t(1) << masks.size(); ++b) {
            uintptr_t p = uintptr_t(rows[r]);
            for (size_t i = 0; i < masks.size(); ++i) if (b >> i & 1) p ^= masks[i];
            lines[r % (readers + 1)].push_back(reinterpret_cast<char*>(p));
        }
    for (auto& l : lines) std::shuffle(l.begin(), l.end(), rng);

    g_gap = 0;
    std::vector<std::thread> threads;
    threads.emplace_back(writer, cpus[0], std::cref(lines[0]));
    for (size_t i = 0; i < readers; ++i) threads.emplace_back(reader, int(i), cpus[i + 1], std::cref(lines[i + 1]));
    usleep(20000);

    const std::vector<Unit> units = find_units(prefix);
    std::vector<std::pair<Unit, u64>> all;
    for (const Unit& u : units) for (u64 e : kInserts) all.push_back({u, e});
    const std::vector<double> ins = rates(all, 50);
    const size_t hot = std::max_element(ins.begin(), ins.end()) - ins.begin();
    double total = 0;
    for (double x : ins) total += x;
    const Unit unit = units[hot / 2];
    const int pch = int(hot % 2);
    printf("%s pseudo-channel %d gets %.0f%% of all WPQ inserts\n", unit.name.c_str(), pch, 100 * ins[hot] / total);

    FILE* f = csv.empty() ? nullptr : fopen(csv.c_str(), "w");
    if (!csv.empty() && !f) die("cannot write " + csv);
    if (f) fprintf(f, "readers,gap_cycles,read_gbps,write_gbps,level,share_of_cycles,rises_per_1000_writes\n");

    if (active.empty()) active.push_back(int(readers));
    for (int r : active)
        for (int gap : gaps) {
            g_readers = r;
            g_gap = gap;
            usleep(5000);
            const std::vector<double> s = rates({{unit, kReadInserts[pch]}, {unit, kInserts[pch]}, {unit, kReadOccupancy[pch]}, {unit, kOccupancy[pch]}}, 50);
            const double hclk = rates({{unit, kHclk}}, 20)[0];
            const double busy = rates({{unit, kReadOccupancy[pch] | at_least(1)}}, 20)[0] / hclk;
            std::vector<double> share(max_n + 1), rises(max_n + 1);
            for (int n = 1; n <= max_n; ++n) {
                const std::vector<double> v = rates({{unit, kOccupancy[pch] | at_least(n)}, {unit, kOccupancy[pch] | at_least(n) | kEdge}}, ms);
                share[n] = v[0] / hclk;
                rises[n] = 1000 * v[1] / s[1];
                if (f) fprintf(f, "%d,%d,%.2f,%.2f,%d,%.6f,%.3f\n", r, gap, s[0] * 64e-9, s[1] * 64e-9, n, share[n], rises[n]);
            }
            printf("\nreaders %d, one write per %d cycles: read %.1f GB/s, write %.1f GB/s, average RPQ %.1f, WPQ %.1f, reads pending %.1f%% of the time\n",
                   r, gap, s[0] * 64e-9, s[1] * 64e-9, s[2] / hclk, s[3] / hclk, 100 * busy);
            printf("  level  share%%   rises per 1000 writes\n");
            for (int n = 2; n <= max_n; n += 2) printf("  %5d %7.2f %9.2f\n", n, 100 * share[n], rises[n]);
        }
    g_stop = true;
    for (auto& t : threads) t.join();
    if (f) fclose(f);
    return 0;
}
