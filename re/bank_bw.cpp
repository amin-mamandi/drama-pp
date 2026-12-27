// bank_bw: bandwidth of one DRAM bank, alone or shared by two threads.
//
// Every line a thread touches is in a different row of its bank, so each access
// is a row miss and the bank's row cycle (not the bus) sets the bandwidth.
//
//   read   : load + clflushopt per line. The flush makes the next pass miss again.
//   write  : 8-byte store + clwb per line. The store first reads the line (RFO),
//            so DRAM sees a read and a write per line; clwb then writes it back.
//   ntwrite: full-line non-temporal store (movnti x 8). Write only, no RFO:
//            the cleanest write number.
//   Each pass touches every line once and ends with mfence, inside the timing.
//
// TLB warmup: before the first pass and before every pass, each thread loads one
// "warm" line in every huge page it measures. A warm line is in another bank group
// than both measured banks, so it never opens a measured row. It stays cached, so
// after the first touch it costs no DRAM traffic; it only refills the TLB entry.
//
// Threads:
//   (default)  1 thread on bank A
//   -s         2 threads on bank A, different rows       -> expect each ~1/2
//   -b B       2 threads, thread 1 on bank B             -> expect each ~1x if independent
//   -x BIT     2 threads, thread 1 on the bank you reach by flipping physical BIT
//
// Build: g++ -O2 -std=c++11 -pthread bank_bw.cpp -o bank_bw
// Run:   sudo numactl -N 2 -m 2 ./bank_bw -m map512.txt -a 0 -x 23
//        ./bank_bw -m map512.txt -l       (list the map; no root needed)
#include <emmintrin.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <fstream>
#include <pthread.h>
#include <random>
#include <set>
#include <string>
#include <sys/mman.h>
#include <thread>
#include <unistd.h>
#include <vector>
#include "bank_mapping.h"
#ifndef MAP_HUGE_SHIFT
#define MAP_HUGE_SHIFT 26
#endif

static inline void clflushopt(volatile void* p) { asm volatile("clflushopt (%0)" : : "r"(p) : "memory"); }
static inline void clwb(volatile void* p) { asm volatile("clwb (%0)" : : "r"(p) : "memory"); }
static inline void movnti(volatile void* p, uint64_t v) { asm volatile("movnti %1, (%0)" : : "r"(p), "r"(v) : "memory"); }

static void die(const std::string& m) { fprintf(stderr, "error: %s\n", m.c_str()); exit(1); }

// ---- options ----
static std::string g_map, g_op = "read";
static uint64_t g_a = 0, g_b = 0;
static int g_threads = 1, g_cpu[2] = {16, 17}, g_passes = 10000;
static size_t g_rows = 256, g_gb = 4;
// Physical bits that select the DRAM row. Default from the BIOS address translation
// on emerald node 2: bits 17-19 and 25 and up. Bits 7, 10-14 and 24 are column bits,
// so two lines 8 KB apart (bit 13) are usually in the SAME row.
static uint64_t g_row_mask = (7ULL << 17) | (~0ULL << 25);

static uint64_t parse_bits(const std::string& s) { // "17-19,25-" -> mask
    uint64_t m = 0;
    size_t i = 0;
    while (i < s.size()) {
        size_t j = s.find(',', i);
        if (j == std::string::npos) j = s.size();
        const std::string t = s.substr(i, j - i);
        const size_t d = t.find('-');
        const int lo = atoi(t.c_str()), hi = d == std::string::npos ? lo : (d + 1 < t.size() ? atoi(t.c_str() + d + 1) : 63);
        if (lo < 0 || hi > 63 || lo > hi) die("bad bit list: " + s);
        for (int b = lo; b <= hi; ++b) m |= 1ULL << b;
        i = j + 1;
    }
    return m;
}

// ---- memory: huge pages and their physical addresses ----
static std::vector<uint64_t> g_page_pa; // physical address of each huge page
static char* g_base;
static size_t g_page_size;

static void setup_memory() {
    const size_t size = g_gb << 30;
    void* m = MAP_FAILED;
    for (int s : {30, 21}) {
        m = mmap(NULL, size, PROT_READ | PROT_WRITE,
                 MAP_PRIVATE | MAP_ANONYMOUS | MAP_HUGETLB | MAP_POPULATE | (s << MAP_HUGE_SHIFT), -1, 0);
        if (m != MAP_FAILED) { g_page_size = 1ULL << s; break; }
    }
    if (m == MAP_FAILED) die("no huge pages for " + std::to_string(g_gb) + " GB on this node; lower -g");
    g_base = static_cast<char*>(m);
    const int fd = open("/proc/self/pagemap", O_RDONLY);
    if (fd < 0) die("cannot open /proc/self/pagemap");
    const size_t ps = sysconf(_SC_PAGESIZE);
    for (size_t o = 0; o < size; o += g_page_size) {
        uint64_t e = 0;
        if (pread(fd, &e, 8, off_t(uintptr_t(g_base + o) / ps * 8)) != 8 || !(e >> 63)) die("page not present");
        const uint64_t pfn = e & ((1ULL << 55) - 1);
        if (!pfn) die("physical addresses are hidden; run with sudo");
        g_page_pa.push_back(pfn * ps);
    }
    close(fd);
}

static size_t page_of(const char* va) { return size_t(va - g_base) / g_page_size; }

// Collect `need` lines of `bank`, each in a different row.
static std::vector<char*> find_rows(const drama::Region& R, uint64_t bank, size_t need) {
    std::set<uint64_t> rows;
    std::vector<char*> out;
    for (size_t pg = 0; pg < g_page_pa.size() && out.size() < need; ++pg) {
        for (uint64_t off = 0; off < g_page_size && out.size() < need; off += 64) {
            const uint64_t pa = g_page_pa[pg] + off;
            if (!R.contains(pa) || R.color(pa) != bank || rows.count(pa & g_row_mask)) continue;
            rows.insert(pa & g_row_mask);
            out.push_back(g_base + pg * g_page_size + off);
        }
    }
    if (out.size() < need)
        die("bank " + std::to_string(bank) + ": found " + std::to_string(out.size()) + " rows, need " +
            std::to_string(need) + "; raise -g or lower -n");
    std::shuffle(out.begin(), out.end(), std::mt19937(7));
    return out;
}

// One warm line per huge page of L, in another bank group than A and B (so in another
// bank, hence another row, and never a BA1 partner). Without hierarchy labels in the
// map: just another bank ID than A and B.
static std::vector<char*> find_warm(const drama::Region& R, const std::vector<char*>& L) {
    const size_t shift = R.bank_group_bits ? R.functions.size() - R.bank_group_bits : 0;
    std::set<size_t> pages;
    for (char* c : L) pages.insert(page_of(c));
    std::vector<char*> out;
    for (size_t pg : pages) {
        for (uint64_t off = 0; off < g_page_size; off += 64) {
            const uint64_t pa = g_page_pa[pg] + off;
            if (!R.contains(pa)) continue;
            const uint64_t c = R.color(pa) >> shift;
            if (c == g_a >> shift || c == g_b >> shift) continue;
            out.push_back(g_base + pg * g_page_size + off);
            break;
        }
    }
    if (out.size() != pages.size()) die("no warm line in some huge page");
    return out;
}

// ---- the measured loops ----
static std::atomic<int> g_bar_count{0}, g_bar_sense{0};
static void barrier(int& sense) {
    if (g_threads == 1) return;
    sense ^= 1;
    if (g_bar_count.fetch_add(1) == g_threads - 1) { g_bar_count.store(0); g_bar_sense.store(sense); }
    else while (g_bar_sense.load() != sense) _mm_pause();
}

struct Result { double ns = 0; size_t lines = 0; };

static void worker(int id, const std::vector<char*>& L, const std::vector<char*>& W, Result* res) {
    cpu_set_t set; CPU_ZERO(&set); CPU_SET(g_cpu[id], &set);
    if (pthread_setaffinity_np(pthread_self(), sizeof set, &set)) die("cannot pin to cpu " + std::to_string(g_cpu[id]));
    const int mode = g_op == "read" ? 0 : g_op == "write" ? 1 : 2;
    const uint64_t v = 0xdeadbeefdeadbeefULL;
    int sense = 0;
    uint64_t sink = 0;
    for (char* c : L) clflushopt(c); // start with nothing cached
    _mm_mfence();
    const int warm = std::max(10, g_passes / 20);
    for (int pass = -warm; pass < g_passes; ++pass) {
        for (char* w : W) sink += *reinterpret_cast<volatile uint64_t*>(w); // TLB warmup (cache hits after pass 1)
        _mm_mfence();
        barrier(sense);
        const auto t0 = std::chrono::steady_clock::now();
        if (mode == 0) {
            for (char* c : L) { sink += *reinterpret_cast<volatile uint64_t*>(c); clflushopt(c); }
        } else if (mode == 1) {
            for (char* c : L) { *reinterpret_cast<volatile uint64_t*>(c) = v; clwb(c); }
        } else {
            for (char* c : L) for (int k = 0; k < 64; k += 8) movnti(c + k, v);
        }
        _mm_mfence(); // loads have their data, flushes and stores have left the core
        const auto t1 = std::chrono::steady_clock::now();
        if (pass >= 0) { res->ns += std::chrono::duration<double, std::nano>(t1 - t0).count(); res->lines += L.size(); }
    }
    asm volatile("" : : "r"(sink));
}

// ---- map helpers ----
static uint64_t flip_mask(const drama::Region& R, int bit) { // bank-ID bits that flipping physical `bit` changes
    uint64_t m = 0;
    for (size_t i = 0; i < R.functions.size(); ++i) if (R.functions[i] >> bit & 1) m |= 1ULL << i;
    return m;
}

static const char* level(const drama::Region& R, size_t i) {
    const size_t m = R.functions.size();
    if (!R.bank_group_bits) return "";
    if (i < m - R.bank_group_bits) return "bank";
    if (!R.rank_bits || i < m - R.rank_bits) return "bank group";
    if (!R.subchannel_bits || i < m - R.subchannel_bits) return "rank/DIMM";
    if (!R.channel_bits || i < m - R.channel_bits) return "subchannel";
    return "channel";
}

static void list_map(const drama::Region& R) {
    printf("%llu banks. Bank-ID bit = XOR of these physical address bits:\n", (unsigned long long)R.bank_count());
    for (size_t i = 0; i < R.functions.size(); ++i) {
        printf("  bit %zu:", i);
        for (int b = 0; b < 64; ++b) if (R.functions[i] >> b & 1) printf(" %d", b);
        printf("   %s\n", level(R, i));
    }
}

int main(int argc, char** argv) {
    bool list = false, same = false, have_b = false;
    uint64_t b_arg = 0;
    int xbit = -1, c;
    while ((c = getopt(argc, argv, "m:a:b:x:so:n:p:g:c:R:lh")) != -1) {
        switch (c) {
        case 'm': g_map = optarg; break;
        case 'a': g_a = strtoull(optarg, 0, 0); break;
        case 'b': b_arg = strtoull(optarg, 0, 0); have_b = true; break;
        case 'x': xbit = atoi(optarg); break;
        case 's': same = true; break;
        case 'o': g_op = optarg; break;
        case 'n': g_rows = strtoul(optarg, 0, 0); break;
        case 'p': g_passes = atoi(optarg); break;
        case 'g': g_gb = strtoul(optarg, 0, 0); break;
        case 'c': if (sscanf(optarg, "%d,%d", &g_cpu[0], &g_cpu[1]) < 1) die("-c needs cpu0[,cpu1]"); break;
        case 'R': g_row_mask = parse_bits(optarg); break;
        case 'l': list = true; break;
        default:
            printf("usage: %s -m map.txt [-a bank] [-s | -b bank | -x bit] [-o read|write|ntwrite]\n"
                   "       [-n rows=256] [-p passes=10000] [-g GB=4] [-c cpu0,cpu1=16,17] [-R rowbits=17-19,25-] [-l]\n", argv[0]);
            return c == 'h' ? 0 : 1;
        }
    }
    if (g_map.empty()) die("-m map.txt is required");
    if (g_op != "read" && g_op != "write" && g_op != "ntwrite") die("-o must be read, write or ntwrite");
    if (same + have_b + (xbit >= 0) > 1) die("use only one of -s, -b, -x");
    if (!g_rows || g_passes < 1 || !g_gb) die("-n, -p and -g must be positive");
    std::ifstream in(g_map);
    if (!in) die("cannot open " + g_map);
    const std::vector<drama::Region> regions = drama::read_map(in);
    if (regions.size() != 1 || regions[0].interleave.enabled()) die("needs a map with one plain region");
    const drama::Region& R = regions[0];
    if (list) { list_map(R); return 0; }
    if (g_a >= R.bank_count()) die("bank A out of range");

    g_b = g_a;
    if (same) g_threads = 2;
    if (have_b) {
        g_threads = 2;
        g_b = b_arg;
        if (g_b >= R.bank_count()) die("bank B out of range");
    }
    if (xbit >= 0) {
        g_threads = 2;
        const uint64_t m = flip_mask(R, xbit);
        if (!m) fprintf(stderr, "note: bit %d is in no map function, so thread 1 uses the same bank ID\n", xbit);
        g_b = g_a ^ m;
    }

    setup_memory();
    std::vector<std::vector<char*>> L(2), W(2);
    if (g_threads == 2 && g_b == g_a) { // same bank: split one set of rows
        std::vector<char*> all = find_rows(R, g_a, 2 * g_rows);
        L[0].assign(all.begin(), all.begin() + g_rows);
        L[1].assign(all.begin() + g_rows, all.end());
    } else {
        L[0] = find_rows(R, g_a, g_rows);
        if (g_threads == 2) L[1] = find_rows(R, g_b, g_rows);
    }
    for (int t = 0; t < g_threads; ++t) W[t] = find_warm(R, L[t]);

    std::vector<Result> res(2);
    std::vector<std::thread> th;
    for (int t = 0; t < g_threads; ++t) th.emplace_back(worker, t, std::cref(L[t]), std::cref(W[t]), &res[t]);
    for (auto& t : th) t.join();

    printf("%s, %s, %zu rows/thread, %d passes, %zu MB pages\n", g_map.c_str(), g_op.c_str(), g_rows, g_passes, g_page_size >> 20);
    double total = 0;
    for (int t = 0; t < g_threads; ++t) {
        const double gbps = res[t].lines * 64.0 / res[t].ns, ns = res[t].ns / res[t].lines;
        total += gbps;
        printf("  thread %d  cpu %-3d bank 0x%03llx  %6.3f GB/s  %6.1f ns/line  (%zu huge pages, TLB-warmed)\n", t, g_cpu[t],
               (unsigned long long)(t ? g_b : g_a), gbps, ns, W[t].size());
    }
    if (g_threads == 2) printf("  total                         %6.3f GB/s\n", total);
    return 0;
}
