// pair_bw: write bandwidth of every bank pair that a timing map merges.
//
// For each conflict group of the map, take cache lines in one bank and partners
// that differ only in one physical address bit (-x, default 23). Time
// non-temporal writes to bank A alone, to partner bank B alone, then alternating A,B,A,B...
//   ratio = BW(A and B) / mean(BW(A), BW(B))
// About 1x: the pair shares one bank's throughput. About 2x: independent banks.
//
// Every line sits in a different row, so the bank itself is the bottleneck. With
// one open row, the DDR5 same-bank-group write gap could cap independent banks too.
//
// Controls, measured in the same group with the same bank A:
//   same bank : A alternated with other rows of A     (expect about 1x)
//   bit 16    : partner in another bank group         (expect about 2x)
//   bit 15    : another bank function, for comparison (1.3-1.45x in earlier runs)
//
// Build: make pair_bw
// DDR5:  sudo numactl -N 2 -m 2 build/pair_bw -P machines/xeon-max-9462/ddr5/map-bios.txt -c 16 -g 160
// HBM:   sudo numactl -N 0 -m 4 build/pair_bw -P machines/xeon-max-9462/hbm2e/map-bios.txt
//            -x 17 -C 12,18 -R 21 -g 7 -c 4       (same command, continued)
//
// The defaults for -x, -C and -R fit DDR5 on the Xeon Max 9462. Set them for other memory.
#include <emmintrin.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <fstream>
#include <random>
#include <sched.h>
#include <set>
#include <sstream>
#include <string>
#include <sys/mman.h>
#include <unistd.h>
#include <unordered_map>
#include <vector>
#include "bank_mapping.h"
#ifndef MAP_HUGE_SHIFT
#define MAP_HUGE_SHIFT 26
#endif

typedef std::vector<char*> Lines;
static int g_row_shift = 25;          // take one line per 2^25 B = 32 MB block; this bit and all above must be row bits
static const double kOne = 1.25;      // ratio at or below: behaves as one bank
static const double kTwo = 1.70;      // ratio at or above: behaves as two banks

static void die(const std::string& m) { fprintf(stderr, "error: %s\n", m.c_str()); exit(1); }

// ---- memory: huge pages, with a physical -> virtual lookup ----
static std::unordered_map<uint64_t, char*> g_page; // physical page number -> address
static int g_shift = 30;

static void setup_memory(size_t gb) {
    const size_t size = gb << 30;
    void* m = MAP_FAILED;
    for (int s : {30, 21}) {
        g_shift = s;
        m = mmap(NULL, size, PROT_READ | PROT_WRITE,
                 MAP_PRIVATE | MAP_ANONYMOUS | MAP_HUGETLB | MAP_POPULATE | (s << MAP_HUGE_SHIFT), -1, 0);
        if (m != MAP_FAILED) break;
    }
    if (m == MAP_FAILED) die("no huge pages for " + std::to_string(gb) + " GB; lower -g or reserve more");
    const int fd = open("/proc/self/pagemap", O_RDONLY);
    if (fd < 0) die("cannot open /proc/self/pagemap");
    const size_t ps = sysconf(_SC_PAGESIZE);
    for (size_t o = 0; o < size; o += 1ULL << g_shift) {
        char* va = static_cast<char*>(m) + o;
        uint64_t e = 0;
        if (pread(fd, &e, 8, off_t(uintptr_t(va) / ps * 8)) != 8 || !(e >> 63)) die("page not present");
        const uint64_t pfn = e & ((1ULL << 55) - 1);
        if (!pfn) die("physical addresses are hidden; run with sudo");
        g_page[(pfn * ps) >> g_shift] = va;
    }
    close(fd);
}

static char* to_virt(uint64_t pa) {
    const auto it = g_page.find(pa >> g_shift);
    return it == g_page.end() ? nullptr : it->second + (pa & ((1ULL << g_shift) - 1));
}

// ---- timed loop: 8 non-temporal 8-byte stores = one full 64-byte line. Returns GB/s ----
// movnti, which is also what GCC emits for the movntq intrinsic on x86-64.
__attribute__((noinline)) static double stream(const Lines& l, int iters) {
    const long long v = 0x5a5a5a5a5a5a5a5aLL;
    _mm_sfence(); // drain the previous measurement, outside the timed region
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < iters; ++i)
        for (char* c : l) {
            long long* p = reinterpret_cast<long long*>(c);
            _mm_stream_si64(p + 0, v); _mm_stream_si64(p + 1, v); _mm_stream_si64(p + 2, v); _mm_stream_si64(p + 3, v);
            _mm_stream_si64(p + 4, v); _mm_stream_si64(p + 5, v); _mm_stream_si64(p + 6, v); _mm_stream_si64(p + 7, v);
        }
    const auto t1 = std::chrono::steady_clock::now();
    return double(iters) * l.size() * 64 / std::chrono::duration<double, std::nano>(t1 - t0).count();
}

static double median(std::vector<double> v) {
    std::sort(v.begin(), v.end());
    const size_t n = v.size();
    return n ? (v[(n - 1) / 2] + v[n / 2]) / 2 : 0;
}

static Lines alternate(const Lines& a, const Lines& b) {
    Lines r;
    for (size_t i = 0; i < a.size(); ++i) { r.push_back(a[i]); r.push_back(b[i]); }
    return r;
}

// The one map function that flipping physical bit `b` changes.
static int function_of(const drama::Region& R, int b) {
    int f = -1;
    for (size_t i = 0; i < R.functions.size(); ++i)
        if (R.functions[i] >> b & 1) {
            if (f >= 0) die("bit " + std::to_string(b) + " is in more than one map function");
            f = int(i);
        }
    if (f < 0) die("bit " + std::to_string(b) + " is in no map function");
    return f;
}

int main(int argc, char** argv) {
    std::string map_file, csv = "pair_bw.csv", controls = "16,15";
    int flip = 23, iters = 200, reps = 5, cpu = -1, c;
    size_t lines = 512, gb = 40, limit = 0;
    while ((c = getopt(argc, argv, "P:x:C:k:i:r:g:n:c:o:R:h")) != -1) {
        switch (c) {
        case 'P': map_file = optarg; break;
        case 'x': flip = atoi(optarg); break;
        case 'C': controls = optarg; break;
        case 'k': lines = strtoul(optarg, 0, 0); break;
        case 'i': iters = atoi(optarg); break;
        case 'r': reps = atoi(optarg); break;
        case 'g': gb = strtoul(optarg, 0, 0); break;
        case 'n': limit = strtoul(optarg, 0, 0); break;
        case 'c': cpu = atoi(optarg); break;
        case 'o': csv = optarg; break;
        case 'R': g_row_shift = atoi(optarg); break;
        default:
            printf("usage: %s -P map.txt [-x flip_bit=23] [-C control_bits=16,15] [-k rows_per_bank=512]\n"
                   "       [-i iterations=200] [-r repeats=5] [-g GB=40] [-n only_first_n_groups] [-c cpu] [-o out.csv]\n"
                   "       [-R lowest_row_bit=25, at least 21]\n", argv[0]);
            return c == 'h' ? 0 : 1;
        }
    }
    if (map_file.empty()) die("-P map.txt is required");
    if (g_row_shift < 21 || g_row_shift > 34) die("-R must be 21 to 34");
    if (!lines || iters < 1 || reps < 1 || !gb) die("-k, -i, -r and -g must be positive");
    std::ifstream in(map_file);
    if (!in) die("cannot open " + map_file);
    const std::vector<drama::Region> regions = drama::read_map(in);
    if (regions.size() != 1 || regions[0].interleave.enabled()) die("needs a map with one plain region");
    const drama::Region& R = regions[0];

    const int hidden = function_of(R, flip);
    std::vector<int> bits(1, flip); // bits[0] = the pair under test, the rest are controls
    { std::stringstream ss(controls); std::string t; while (std::getline(ss, t, ',')) if (!t.empty()) bits.push_back(atoi(t.c_str())); }
    if (bits.size() < 2) die("-C needs at least one control bit");
    for (size_t i = 1; i < bits.size(); ++i) if (function_of(R, bits[i]) == hidden) die("a control bit flips the function under test");

    if (cpu < 0) cpu = sched_getcpu();
    cpu_set_t set; CPU_ZERO(&set); CPU_SET(cpu, &set);
    if (sched_setaffinity(0, sizeof set, &set)) die("cannot pin to cpu " + std::to_string(cpu));
    setup_memory(gb);

    std::set<uint64_t> cs;
    for (const auto& p : g_page)
        for (uint64_t a = p.first << g_shift; a < (p.first + 1) << g_shift; a += 1ULL << 21) cs.insert(a >> g_row_shift);
    std::vector<uint64_t> chunks(cs.begin(), cs.end());
    std::mt19937_64 rng(1);

    const size_t all = 1ULL << (R.functions.size() - 1), groups = limit ? std::min(limit, all) : all;
    printf("%zu groups, flip bit %d (map function %d), cpu %d, %zu GB in %s pages, %zu rows per bank, %d x %d passes\n",
           groups, flip, hidden, cpu, gb, g_shift == 30 ? "1 GB" : "2 MB", lines, reps, iters);
    FILE* f = fopen(csv.c_str(), "w");
    if (!f) die("cannot write " + csv);
    fprintf(f, "group,phys_a,phys_b,gbps_a,gbps_b,gbps_pair,ratio,ratio_same_bank");
    for (size_t i = 1; i < bits.size(); ++i) fprintf(f, ",ratio_bit%d", bits[i]);
    fprintf(f, ",verdict\n");

    std::vector<std::vector<double>> sum(bits.size() + 2); // [0] one-bank GB/s, [1] same bank, [2..] per bit
    std::vector<size_t> two, odd, bad;
    size_t one = 0;
    for (size_t g = 0; g < groups; ++g) {
        // Bank A of group g: put a 0 back where the hidden function's bit was removed.
        const uint64_t low = g & ((1ULL << hidden) - 1), bank = ((g >> hidden) << (hidden + 1)) | low;
        std::vector<Lines> L(bits.size() + 2); // A, more rows of A, then one partner list per bit
        uint64_t pa0 = 0;
        std::shuffle(chunks.begin(), chunks.end(), rng);
        for (size_t k = 0; k < chunks.size() && L[1].size() < lines; ++k) {
            const uint64_t span = 1ULL << g_row_shift, base = chunks[k] << g_row_shift;
            for (uint64_t t = 0; t < 32 * R.bank_count(); ++t) { // a random line is in the bank 1 time in bank_count
                const uint64_t pa = base + (rng() % span & ~63ULL);
                if (!R.contains(pa) || R.color(pa) != bank) continue;
                Lines hit(1, to_virt(pa));
                for (int b : bits) {
                    const uint64_t q = pa ^ (1ULL << b);
                    hit.push_back(R.contains(q) ? to_virt(q) : nullptr);
                }
                if (std::count(hit.begin(), hit.end(), nullptr)) continue;
                if (L[0].size() < lines) {
                    if (L[0].empty()) pa0 = pa;
                    L[0].push_back(hit[0]);
                    for (size_t i = 0; i < bits.size(); ++i) L[i + 2].push_back(hit[i + 1]);
                } else {
                    L[1].push_back(hit[0]);
                }
                break; // next block, so next row
            }
        }
        if (L[1].size() < lines) die("group " + std::to_string(g) + ": not enough rows mapped; raise -g or lower -k");

        std::vector<Lines> job; // 0: A alone, 1: B alone, 2: A + more A, 3: A + B, 4..: A + control
        job.push_back(L[0]); job.push_back(L[2]);
        for (size_t i = 1; i < L.size(); ++i) job.push_back(alternate(L[0], L[i]));
        std::vector<std::vector<double>> bw(job.size());
        for (const auto& j : job) stream(j, 1); // warm up
        for (int r = 0; r < reps; ++r)
            for (size_t j = 0; j < job.size(); ++j) { const size_t x = (j + r) % job.size(); bw[x].push_back(stream(job[x], iters)); }
        const double a = median(bw[0]), b = median(bw[1]), base = (a + b) / 2;
        std::vector<double> ra;
        for (size_t j = 2; j < job.size(); ++j) ra.push_back(median(bw[j]) / base); // same bank, pair, controls

        // A verdict only counts if this group's own controls behaved.
        const char* v = "unclear";
        if (ra[0] > kOne || ra[2] < kTwo) { v = "control_failed"; bad.push_back(g); }
        else if (ra[1] <= kOne) { v = "one_bank"; ++one; }
        else if (ra[1] >= kTwo) { v = "two_banks"; two.push_back(g); }
        else odd.push_back(g);

        fprintf(f, "%zu,0x%llx,0x%llx,%.3f,%.3f,%.3f,%.3f,%.3f", g, (unsigned long long)pa0,
                (unsigned long long)(pa0 ^ (1ULL << flip)), a, b, median(bw[3]), ra[1], ra[0]);
        for (size_t j = 2; j < ra.size(); ++j) fprintf(f, ",%.3f", ra[j]);
        fprintf(f, ",%s\n", v);
        fflush(f);
        sum[0].push_back(base);
        for (size_t j = 0; j < ra.size(); ++j) sum[j + 1].push_back(ra[j]);
        if (g % 16 == 15 || g + 1 == groups) { printf("\r%zu/%zu groups", g + 1, groups); fflush(stdout); }
    }
    fclose(f);

    auto row = [](const std::string& n, std::vector<double> v, const char* u) {
        const double m = median(v);
        printf("  %-28s %7.2f %7.2f %7.2f %s\n", n.c_str(), *std::min_element(v.begin(), v.end()), m, *std::max_element(v.begin(), v.end()), u);
    };
    auto list = [](const char* n, const std::vector<size_t>& v) {
        printf("  %-28s %zu", n, v.size());
        for (size_t i = 0; i < v.size() && i < 20; ++i) printf("%s%zu", i ? " " : "   groups ", v[i]);
        printf("%s\n", v.size() > 20 ? " ..." : "");
    };
    printf("\n\n  %-28s %7s %7s %7s\n", "", "min", "median", "max");
    row("one bank alone", sum[0], "GB/s");
    row("bit " + std::to_string(flip) + " partner", sum[2], "x");
    row("control: same bank", sum[1], "x");
    for (size_t i = 1; i < bits.size(); ++i) row("control: bit " + std::to_string(bits[i]), sum[i + 2], "x");
    printf("\n  %-28s %zu\n", "act as one bank", one);
    list("act as two banks", two);
    list("in between", odd);
    list("controls failed, ignore", bad);
    printf("\nPer-group results: %s\n", csv.c_str());
    return 0;
}
