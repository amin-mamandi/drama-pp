// bank_bw: how much bandwidth does one thread get from the DRAM banks you choose?
//
//   sudo numactl -N 2 -m 2 ./bank_bw -m map512.txt -b 0        one bank
//   sudo numactl -N 2 -m 2 ./bank_bw -m map512.txt -b 4-7      banks 4 to 7
//   sudo numactl -N 2 -m 2 ./bank_bw -m map512.txt -b 0,1,8-9  banks 0, 1, 8 and 9
//   ./bank_bw -m map512.txt -l                         explain the bank numbers (no sudo)
//
// To see if two banks are independent, run it in two terminals at the same time:
//   same bank         -> each gets about half
//   independent banks -> each keeps its full bandwidth
// Each run takes a cpu that no other bank_bw is using.
//
// How it works:
//   1. Allocate huge pages and look up their physical addresses.
//   2. Use the map to pick `-r` lines in each bank, each in a different row.
//   3. Go over the lines again and again (one time over = one pass), taking the banks in
//      turn: 4 5 6 7 4 5 6 7 ... Every access must open a new row, so with few banks the
//      banks limit the speed. With many, the core or the bus does.
//   4. Print the bandwidth every second until Ctrl+C.
//
// Operations (-o):
//   read     load + clflushopt per line, so the next pass misses the cache again
//   write    8-byte store + clwb per line: DRAM sees a read (RFO) and a write
//   ntwrite  one 64-byte non-temporal store (AVX-512 vmovntdq): DRAM sees only a write
//
// Before each pass, untimed, it loads one "warm" line per huge page it uses, to keep the
// TLB filled. Warm lines are in another bank group if there is one, and stay cached.
//
// Build: g++ -O2 -std=c++11 bank_bw.cpp -o bank_bw
#include <immintrin.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <fstream>
#include <random>
#include <sched.h>
#include <set>
#include <string>
#include <stddef.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <vector>
#include "bank_mapping.h"
#ifndef MAP_HUGE_SHIFT
#define MAP_HUGE_SHIFT 26
#endif

static inline void clflushopt(volatile void* p) { asm volatile("clflushopt (%0)" : : "r"(p) : "memory"); }
static inline void clwb(volatile void* p) { asm volatile("clwb (%0)" : : "r"(p) : "memory"); }

static void die(const std::string& m) { fprintf(stderr, "error: %s\n", m.c_str()); exit(1); }

// ---- options ----
static size_t g_rows = 256, g_gb = 4;
static long g_passes = 0;     // 0 = run until Ctrl+C
static double g_interval = 1; // seconds between reports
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

static uint64_t number(const std::string& s, const char* opt) { // decimal or 0x hex
    char* end;
    const uint64_t v = strtoull(s.c_str(), &end, 0);
    if (s.empty() || *end || s[0] == '-') die(std::string("bad number '") + s + "' for " + opt);
    return v;
}

static std::vector<uint64_t> parse_banks(const std::string& s, uint64_t count) { // "0,1,8-9"
    std::vector<uint64_t> out;
    std::set<uint64_t> seen;
    for (size_t i = 0; i <= s.size();) {
        const size_t j = std::min(s.find(',', i), s.size());
        const std::string t = s.substr(i, j - i);
        const size_t d = t.find('-');
        const uint64_t lo = number(t.substr(0, d), "-b"), hi = d == std::string::npos ? lo : number(t.substr(d + 1), "-b");
        if (lo > hi) die("bad bank range '" + t + "'");
        if (hi >= count) die("the map has banks 0 to " + std::to_string(count - 1));
        for (uint64_t b = lo; b <= hi; ++b) {
            if (!seen.insert(b).second) die("bank " + std::to_string(b) + " is listed twice");
            out.push_back(b);
        }
        i = j + 1;
    }
    return out;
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

// Collect `need` lines of each bank, each in a different row, ordered so that the banks
// take turns: first line of every bank, second line of every bank, ...
static std::vector<char*> find_rows(const drama::Region& R, const std::vector<uint64_t>& banks, size_t need) {
    std::vector<int> index(R.bank_count(), -1); // bank -> position in `banks`
    for (size_t i = 0; i < banks.size(); ++i) index[banks[i]] = int(i);
    std::vector<std::set<uint64_t>> rows(banks.size());
    std::vector<std::vector<char*>> found(banks.size());
    size_t missing = banks.size() * need;
    for (size_t pg = 0; pg < g_page_pa.size() && missing; ++pg) {
        for (uint64_t off = 0; off < g_page_size && missing; off += 64) {
            const uint64_t pa = g_page_pa[pg] + off;
            if (!R.contains(pa)) continue;
            const int i = index[R.color(pa)];
            if (i < 0 || found[i].size() == need || !rows[i].insert(pa & g_row_mask).second) continue;
            found[i].push_back(g_base + pg * g_page_size + off);
            --missing;
        }
    }
    std::mt19937 rng(7);
    for (size_t i = 0; i < banks.size(); ++i) {
        if (found[i].size() < need)
            die("bank " + std::to_string(banks[i]) + ": found " + std::to_string(found[i].size()) + " rows, need " +
                std::to_string(need) + "; raise -g or lower -r");
        std::shuffle(found[i].begin(), found[i].end(), rng);
    }
    std::vector<char*> out;
    for (size_t k = 0; k < need; ++k) for (const auto& f : found) out.push_back(f[k]);
    return out;
}

// One warm line per huge page of L. Best: in a bank group that is not measured. If the
// page has none: any line that is not measured (it is cached, so it costs no DRAM access).
static std::vector<char*> find_warm(const drama::Region& R, const std::vector<char*>& L, const std::vector<uint64_t>& banks) {
    const size_t shift = R.bank_group_bits ? R.functions.size() - R.bank_group_bits : 0;
    std::set<uint64_t> used;
    for (uint64_t b : banks) used.insert(b >> shift);
    const std::set<char*> measured(L.begin(), L.end());
    std::set<size_t> pages;
    for (char* c : L) pages.insert(page_of(c));
    std::vector<char*> out;
    for (size_t pg : pages) {
        char *best = NULL, *any = NULL;
        for (uint64_t off = 0; off < g_page_size && !best; off += 64) {
            const uint64_t pa = g_page_pa[pg] + off;
            char* c = g_base + pg * g_page_size + off;
            if (!R.contains(pa) || measured.count(c)) continue;
            if (!used.count(R.color(pa) >> shift)) best = c;
            if (!any) any = c;
        }
        if (!best && !any) die("no warm line in some huge page");
        out.push_back(best ? best : any);
    }
    return out;
}

// ---- cpu ----
// Claim a cpu among bank_bw runs, by binding a socket name. The kernel frees it on exit.
static bool claim_cpu(int cpu) {
    const int fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (fd < 0) die("cannot create a socket");
    sockaddr_un a = {};
    a.sun_family = AF_UNIX;
    const int len = snprintf(a.sun_path + 1, sizeof a.sun_path - 1, "bank_bw.cpu%d", cpu); // no file: name starts with \0
    if (!bind(fd, reinterpret_cast<sockaddr*>(&a), socklen_t(offsetof(sockaddr_un, sun_path) + 1 + len))) return true;
    close(fd);
    return false;
}

static int pin(int cpu) { // cpu < 0: the first allowed one that no other bank_bw uses
    cpu_set_t set;
    if (cpu < 0) {
        if (sched_getaffinity(0, sizeof set, &set)) die("cannot read the allowed cpus");
        for (int i = 0; i < CPU_SETSIZE && cpu < 0; ++i) if (CPU_ISSET(i, &set) && claim_cpu(i)) cpu = i;
        if (cpu < 0) die("every allowed cpu already runs a bank_bw");
    } else if (!claim_cpu(cpu)) {
        die("cpu " + std::to_string(cpu) + " already runs a bank_bw");
    }
    CPU_ZERO(&set);
    if (cpu < CPU_SETSIZE) CPU_SET(cpu, &set);
    if (sched_setaffinity(0, sizeof set, &set)) die("cannot use cpu " + std::to_string(cpu));
    return cpu;
}

// ---- the measured loop ----
static std::atomic<bool> g_stop{false};
static void on_signal(int) { g_stop = true; }

// Write one full line with a single 512-bit store: no RFO and no underfill read.
__attribute__((target("avx512f"), noinline)) static void ntwrite_pass(const std::vector<char*>& lines, uint64_t v) {
    const __m512i z = _mm512_set1_epi64((long long)v);
    for (char* c : lines) _mm512_stream_si512((__m512i*)c, z);
}

// One pass over the lines. Returns the time in ns.
static double run_pass(const std::vector<char*>& lines, const std::vector<char*>& warm, int mode) {
    const uint64_t v = 0xdeadbeefdeadbeefULL;
    uint64_t sink = 0;
    for (char* w : warm) sink += *reinterpret_cast<volatile uint64_t*>(w);
    // _mm_mfence();
    const auto t0 = std::chrono::steady_clock::now();
    if (mode == 0) {
        for (char* c : lines) { sink += *reinterpret_cast<volatile uint64_t*>(c); clflushopt(c); }
    } else if (mode == 1) {
        for (char* c : lines) { *reinterpret_cast<volatile uint64_t*>(c) = v; clwb(c); }
    } else {
        ntwrite_pass(lines, v);
    }
    // _mm_mfence(); // loads have their data, flushes and stores have left the core
    const auto t1 = std::chrono::steady_clock::now();
    asm volatile("" : : "r"(sink));
    return std::chrono::duration<double, std::nano>(t1 - t0).count();
}

// ---- -l: explain the bank numbers ----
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
    printf("Banks 0 to %llu. A bank number is a sum of these values:\n\n  add     selects      address bits (XOR)\n",
           (unsigned long long)R.bank_count() - 1);
    for (size_t i = 0; i < R.functions.size(); ++i) {
        printf("  0x%-4llx  %-11s ", 1ULL << i, level(R, i));
        for (int b = 0; b < 64; ++b) if (R.functions[i] >> b & 1) printf(" %d", b);
        printf("\n");
    }
    printf("\nExample: banks 0 and 0x2 differ only in the 0x2 line. To compare them, run -b 0 in one\nterminal and -b 0x2 in another.\n");
}

static void usage(const char* me) {
    printf("usage: sudo numactl -N 2 -m 2 %s -m map.txt [-b banks] [-o op]\n\n"
           "  -m FILE    bank map (required)\n"
           "  -b BANKS   banks to use, e.g. 0 or 4-7 or 0,1,8-9 (default 0)\n"
           "  -o OP      read, write or ntwrite (default read)\n"
           "  -l         explain the bank numbers of the map, then exit (no sudo)\n\n"
           "  It is always one thread. Run it in two terminals to let banks compete.\n\n"
           "  -p N       run N passes, print the result and exit (default: print until Ctrl+C)\n"
           "  -i SEC     seconds between prints (default 1)\n"
           "  -c CPU     cpu to use (default: the first allowed one that no other bank_bw uses)\n"
           "  -r N       rows per bank (default 256)\n"
           "  -g GB      memory to search for rows (default 4)\n"
           "  -R BITS    physical row bits (default 17-19,25- : correct for emerald)\n", me);
}

int main(int argc, char** argv) {
    std::string map_file, bank_arg = "0", op = "read";
    int cpu = -1, c;
    bool list = false;
    while ((c = getopt(argc, argv, "m:b:o:lp:i:c:r:g:R:h")) != -1) {
        switch (c) {
        case 'm': map_file = optarg; break;
        case 'b': bank_arg = optarg; break;
        case 'o': op = optarg; break;
        case 'l': list = true; break;
        case 'p': g_passes = long(number(optarg, "-p")); if (g_passes < 1) die("-p must be positive"); break;
        case 'i': g_interval = atof(optarg); break;
        case 'c': cpu = int(number(optarg, "-c")); break;
        case 'r': g_rows = number(optarg, "-r"); break;
        case 'g': g_gb = number(optarg, "-g"); break;
        case 'R': g_row_mask = parse_bits(optarg); break;
        default: usage(argv[0]); return c == 'h' ? 0 : 1;
        }
    }
    if (optind < argc) die(std::string("unexpected argument '") + argv[optind] + "'");
    if (map_file.empty()) { usage(argv[0]); return 1; }
    if (!g_rows || !g_gb) die("-r and -g must be positive");
    if (!(g_interval >= 0.01 && g_interval <= 86400)) die("-i must be between 0.01 and 86400 seconds");
    std::ifstream in(map_file);
    if (!in) die("cannot open " + map_file);
    const std::vector<drama::Region> regions = drama::read_map(in);
    if (regions.size() != 1 || regions[0].interleave.enabled()) die("needs a map with one plain region");
    const drama::Region& R = regions[0];
    if (list) { list_map(R); return 0; }

    const std::vector<uint64_t> banks = parse_banks(bank_arg, R.bank_count());
    if (op != "read" && op != "write" && op != "ntwrite") die("-o must be read, write or ntwrite");
    if (op == "ntwrite" && !__builtin_cpu_supports("avx512f")) die("ntwrite needs a CPU with AVX-512");
    const int mode = op == "read" ? 0 : op == "write" ? 1 : 2;

    cpu = pin(cpu);
    setup_memory();
    const std::vector<char*> lines = find_rows(R, banks, g_rows), warm = find_warm(R, lines, banks);
    printf("%zu bank%s (%s), %s, cpu %d%s\n", banks.size(), banks.size() > 1 ? "s" : "", bank_arg.c_str(), op.c_str(), cpu, g_passes ? "" : " (Ctrl+C to stop)");
    fflush(stdout);

    for (char* l : lines) clflushopt(l); // start with nothing cached
    for (size_t i = 0; i < 10 + 500 / banks.size(); ++i) run_pass(lines, warm, mode); // warmup, not counted
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    const double bytes = lines.size() * 64.0; // per pass; bytes per ns = GB/s
    double ns = 0, last_ns = 0;
    long passes = 0, last_passes = 0;
    const auto start = std::chrono::steady_clock::now();
    double next = g_interval;
    while (!g_stop && (!g_passes || passes < g_passes)) {
        ns += run_pass(lines, warm, mode);
        ++passes;
        if (g_passes) continue;
        const double now = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        if (now < next) continue;
        printf("%6.1f s  %7.3f GB/s\n", now, (passes - last_passes) * bytes / (ns - last_ns));
        fflush(stdout);
        last_passes = passes;
        last_ns = ns;
        next = now + g_interval;
    }
    if (passes) printf("average  %7.3f GB/s  (%.3f per bank)\n", passes * bytes / ns, passes * bytes / ns / banks.size());
    return 0;
}
