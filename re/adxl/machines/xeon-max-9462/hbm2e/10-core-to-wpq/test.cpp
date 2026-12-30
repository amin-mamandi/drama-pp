// The path of a write from the core to the write pending queue (WPQ): how many
// requests each stage holds, in which order they leave, and who has to wait.
//
//   core (store buffer, fill buffers) -> ingress queue of a CHA -> TOR of the CHA
//   -> WPQ of the memory controller -> bank
//
// CHA: home agent, one per L3 slice. The address of a line selects the CHA. TOR:
// table of the requests that a CHA is working on.
#include <array>
#include <fstream>
#include <numaif.h>
#include "cha.h"

static const std::vector<int> kCpus = {1, 2, 3, 5, 6, 7, 0, 33, 34, 35, 37, 38};    // load; the probe is on CPU 4

static Lines part(const Lines& x, size_t i, size_t n) { Lines r; for (; i < x.size(); i += n) r.push_back(x[i]); return r; }
static double sum(const std::vector<double>& v) { double s = 0; for (double x : v) s += x; return s; }

static char* memory_on(int node, size_t bytes) {
    void* p = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_HUGETLB | (21 << 26), -1, 0);
    unsigned long mask = 1UL << node;
    if (p == MAP_FAILED || syscall(SYS_mbind, p, bytes, MPOL_BIND, &mask, 64, 0)) die("no huge pages on node " + std::to_string(node));
    memset(p, 1, bytes);
    return static_cast<char*>(p);
}

// Reads with many requests in flight; every line is flushed after use.
__attribute__((target("clflushopt"), noinline)) static void read_flood(Load& load, int cpu, Lines l) {
    pin(cpu);
    const size_t n = l.size();
    for (size_t i = 0; !load.stop; i = (i + 32) % n) {
        for (size_t k = 0; k < 32; ++k) (void)*(volatile char*)l[(i + k) % n];
        for (size_t k = 0; k < 32; ++k) _mm_clflushopt(l[(i + k) % n]);
    }
}

static std::atomic<int> g_burst(0);
static std::atomic<bool> g_stop(false);
static std::atomic<u64> g_issue(0), g_bursts(0);
__attribute__((target("avx512f"))) static void burster(int cpu, const Lines& rows, u64 period) {
    pin(cpu);
    size_t i = 0;
    u64 next = __rdtsc();
    while (!g_stop) {
        while (__rdtsc() < next) _mm_pause();
        next = std::max<u64>(next + period, __rdtsc());
        const u64 t0 = __rdtsc();
        for (int k = g_burst; k > 0; --k) { write_line(rows[i]); if (++i == rows.size()) i = 0; }
        g_issue += __rdtsc() - t0;
        ++g_bursts;
        _mm_sfence();
    }
}

// Independent loads from random lines of a large buffer.
static void load_flood(Load& load, int cpu, const char* p, size_t bytes) {
    pin(cpu);
    u64 x = 1;
    while (!load.stop) for (int i = 0; i < 64; ++i) {
        x = x * 6364136223846793005ULL + 1442695040888963407ULL;
        (void)*(const volatile char*)(p + ((x >> 20) & (bytes - 1) & ~63ULL));
    }
}

// Share of time that a CPU is busy, over `ms` milliseconds (0-1, all programs)
static double busy(int cpu, int ms) {
    auto read = [&] {
        std::ifstream in("/proc/stat");
        std::string name;
        std::array<u64, 8> v{};
        while (in >> name) { for (u64& x : v) in >> x; if (name == "cpu" + std::to_string(cpu)) break; std::getline(in, name); }
        u64 all = 0;
        for (u64 x : v) all += x;
        return std::pair<u64, u64>(all, v[3] + v[4]);
    };
    const auto a = read();
    usleep(ms * 1000);
    const auto b = read();
    return b.first > a.first ? 1 - double(b.second - a.second) / (b.first - a.first) : 0;
}

int main() {
    Lab lab = make_lab(kProbeCpu);
    const double ghz = tsc_ghz();
    const Chas chas(lab);
    const size_t n_cha = chas.units.size();
    const Unit cha0 = chas.units[0];
    std::mt19937_64 rng(1);
    const ChaOf cha_of(chas);
    auto wpq = [&] { return rates({{lab.unit, kOccupancy[lab.pch]}}, 5)[0] / rates({{lab.unit, kHclk}}, 5)[0]; };
    auto rpq = [&] { return rates({{lab.unit, kReadOccupancy[lab.pch]}}, 5)[0] / rates({{lab.unit, kHclk}}, 5)[0]; };
    auto gbps = [&] { return rates({{lab.unit, kInserts[lab.pch]}}, 10)[0] * 64e-9; };

    pin(kProbeCpu);
    std::vector<Lines> by(n_cha);                       // lines of the test bank, for each CHA
    Lines bank;
    for (size_t r = 0; r < lab.rows.size(); ++r) for (int c = 0; c < 16; ++c) {
        const int k = cha_of(lab.at(r, 0, c));
        if (k >= 0) { by[k].push_back(lab.at(r, 0, c)); bank.push_back(lab.at(r, 0, c)); }
    }
    for (Lines& l : by) std::shuffle(l.begin(), l.end(), rng);
    std::shuffle(bank.begin(), bank.end(), rng);

    // ---- Part 1: latency of each level, idle -------------------------------------------
    char* ddr = memory_on(0, 256UL << 20);
    char* cached = memory_on(0, 8UL << 20);
    {
        FILE* f = open_csv("latency.csv");
        fprintf(f, "level,ns\n");
        printf("\npart 1, latency of dependent reads, idle:");
        struct Level { const char* name; char* p; size_t bytes; };
        for (const Level& v : {Level{"L1", cached, 16UL << 10}, Level{"L2", cached, 1UL << 20}, Level{"L3", cached, 8UL << 20}, Level{"DDR5", ddr, 256UL << 20}}) {
            const size_t lines = v.bytes / 64;
            std::vector<uint32_t> order(lines);
            for (size_t i = 0; i < lines; ++i) order[i] = uint32_t(i);
            std::shuffle(order.begin(), order.end(), rng);
            for (size_t i = 0; i < lines; ++i) *reinterpret_cast<u64*>(v.p + 64UL * order[i]) = 64UL * order[(i + 1) % lines];
            u64 at = 0;
            const size_t warm = std::min<size_t>(lines * 2, 500000), count = 500000;
            for (size_t i = 0; i < warm; ++i) at = *reinterpret_cast<volatile u64*>(v.p + at);
            const u64 t0 = __rdtsc();
            for (size_t i = 0; i < count; ++i) at = *reinterpret_cast<volatile u64*>(v.p + at);
            const double ns = (__rdtsc() - t0) / ghz / count;
            printf(" %s %.1f ns%s", v.name, ns, at == ~0ull ? "!" : "");
            fprintf(f, "%s,%.2f\n", v.name, ns);
        }
        printf("\n");
        fclose(f);
    }

    // ---- Part 2: loads that one core can have in progress ------------------------------
    {
        FILE* f = open_csv("fill-buffers.csv");
        fprintf(f, "level,share_of_cycles\n");
        Load l;
        l.threads.emplace_back(load_flood, std::ref(l), 1, ddr, 256UL << 20);
        usleep(5000);
        const Unit core{"cpu", PERF_TYPE_RAW, 1};
        const double cycles = rates({{core, 0x003c}}, 10)[0];
        int top = 0;
        for (int level = 1; level <= 40; ++level) {     // L1D_PEND_MISS.PENDING with a threshold
            const double x = rates({{core, 0x0148 | u64(level) << 24}}, 4)[0] / cycles;
            fprintf(f, "%d,%.6f\n", level, x);
            if (x > 1e-4) top = level;
        }
        printf("\npart 2, one core has at most %d loads in progress (fill buffers)\n", top);
        fclose(f);
    }

    // ---- Part 3: bursts to one bank and one CHA: which queue fills first? ---------------
    {
        FILE* f = open_csv("bursts.csv");
        fprintf(f, "chas,burst,wpq_peak,tor_peak,ingress_peak,issue_ns\n");
        printf("\npart 3, one burst to one bank, highest level in each queue:\n%5s %6s | %4s %4s %8s | %s\n", "CHAs", "burst", "WPQ", "TOR", "ingress", "ns until the core has taken all writes");
        const double period = kBankNs > 80 ? 90 : 60;    // us; longer than one bank needs for the longest burst
        double bank_rate;                               // writes per us of one bank, when flooded
        {
            Load l;
            l.gap = 0;
            l.threads.emplace_back(writer, std::ref(l), 1, by[0]);
            usleep(5000);
            bank_rate = gbps() / 64e-3;
        }
        for (int all : {0, 1}) {
            g_stop = false;
            const Lines& l = all ? bank : by[0];
            std::thread t(burster, 1, std::cref(l), u64(period * 1000 * ghz));
            for (int n : {8, 16, 32, 48, 56, 64, 72, 80, 88, 96, 104, 112, 128, 144, 160, 192, 224, 256, 320, 384, 448, 512}) {
                g_burst = n;
                usleep(500);
                const u64 c0 = g_issue, k0 = g_bursts;
                int w = 0;
                for (int level = 1; level <= kQueue; ++level) if (rates({{lab.unit, kOccupancy[lab.pch] | at_least(level) | kEdge}}, 2)[0] * period * 1e-6 > .5) w = level;
                int q[2] = {0, 0};
                for (int k = 0; k < 2; ++k) {           // sum over the CHAs of the highest level in each
                    std::vector<int> top(n_cha);
                    for (int level = 1; level <= kMaxLevel; ++level) {
                        const std::vector<double> r = chas.rate((k ? kIngress : kTorWrites) | at_least(level) | kEdge, 2);
                        for (size_t i = 0; i < n_cha; ++i) if (r[i] * period * 1e-6 > .5) top[i] = level;
                    }
                    for (int x : top) q[k] += x;
                }
                const double ns = double(g_issue - c0) / (g_bursts - k0) / ghz;
                printf("%5zu %6d | %4d %4d %8d | %.0f\n", all ? n_cha : 1, n, w, q[0], q[1], ns);
                fprintf(f, "%zu,%d,%d,%d,%d,%.0f\n", all ? n_cha : 1, n, w, q[0], q[1], ns);
            }
            g_stop = true;
            t.join();
        }
        fclose(f);

        // Writes that the whole path holds. The core has issued a long burst when all but the held writes have
        // left, and the bank takes one write per 1/bank_rate. The other hardware thread of the core is left
        // alone, or kept busy, because the two share the buffers of the core.
        FILE* g = open_csv("held.csv");
        fprintf(g, "sibling,burst,held,sibling_busy\n");
        printf("  writes held by the path (one CHA) when the core has issued the last write of a burst:\n");
        for (int spin : {0, 1, 0, 1}) {
            Load l;
            if (spin) l.threads.emplace_back([&] { pin(33); volatile u64 x = 0; while (!l.stop) x = x + 1; });
            g_stop = false;
            std::thread t(burster, 1, std::cref(by[0]), u64(period * 1000 * ghz));
            printf("    other hardware thread %-12s", spin ? "kept busy:" : "left alone:");
            for (int n : {256, 320, 384, 448, 512}) {
                g_burst = n;
                usleep(1000);
                const u64 c0 = g_issue, k0 = g_bursts;
                const double b = busy(33, 200);
                const double held = n - double(g_issue - c0) / (g_bursts - k0) / ghz * bank_rate * 1e-3;
                printf(" %d: %.0f (busy %.0f%%)", n, held, 100 * b);
                fprintf(g, "%s,%d,%.1f,%.2f\n", spin ? "busy" : "free", n, held, b);
            }
            printf("\n");
            g_stop = true;
            t.join();
        }
        fclose(g);
    }

    // ---- Part 4: constant floods of one bank --------------------------------------------
    {
        FILE* f = open_csv("steady.csv");
        fprintf(f, "kind,chas,threads,write_gbps,wpq,rpq,tor_one_cha,ingress_one_cha,tor_all_chas,ingress_all_chas,tor_wait_us\n");
        printf("\npart 4, constant load on one bank, average entries:\n%-6s %4s %7s | %5s | %5s %5s | %9s %11s | %9s %11s | %s\n", "kind", "CHAs", "threads", "wr GB/s", "WPQ", "RPQ", "TOR, CHA0", "ingr., CHA0", "TOR, sum", "ingr., sum", "us in TOR");
        for (int reads : {0, 1})
            for (int all : {0, 1})
                for (int n : {1, 2, 4, 8, 12}) {
                    Load l;
                    l.gap = 0;
                    for (int i = 0; i < n; ++i) {
                        const Lines x = part(all ? bank : by[0], i, n);
                        if (reads) l.threads.emplace_back(read_flood, std::ref(l), kCpus[i], x);
                        else l.threads.emplace_back(writer, std::ref(l), kCpus[i], x);
                    }
                    usleep(8000);
                    const std::vector<double> tor = chas.average(kTorCores), in = chas.average(kIngress);
                    const double inserts = sum(chas.rate(cha_event(0x35, 0xc001ff01)));
                    const double g = gbps(), w = wpq(), r = rpq();
                    printf("%-6s %4zu %7d | %7.2f | %5.1f %5.1f | %9.1f %11.1f | %9.1f %11.1f | %.2f\n", reads ? "reads" : "writes", all ? n_cha : 1, n, g, w, r, tor[0], in[0], sum(tor), sum(in), sum(tor) * 1e6 / inserts);
                    fprintf(f, "%s,%zu,%d,%.3f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.3f\n", reads ? "reads" : "writes", all ? n_cha : 1, n, g, w, r, tor[0], in[0], sum(tor), sum(in), sum(tor) * 1e6 / inserts);
                }
        // Exact limit of writes in one TOR
        Load l;
        l.gap = 0;
        for (int i = 0; i < 4; ++i) l.threads.emplace_back(writer, std::ref(l), kCpus[i], part(by[0], i, 4));
        usleep(5000);
        FILE* g = open_csv("tor-levels.csv");
        fprintf(g, "level,share_of_cycles\n");
        const double clk = rates({{cha0, kChaClock}}, 10)[0];
        printf("  writes in the TOR of one CHA, share of time with at least N:");
        for (int level = 1; level <= kMaxLevel; ++level) {
            const double x = rates({{cha0, kTorWrites | at_least(level)}}, 5)[0] / clk;
            fprintf(g, "%d,%.6f\n", level, x);
            if (level >= 24 && level <= 28) printf(" %d: %.3f%%", level, 100 * x);
        }
        printf("\n");
        fclose(g);
        fclose(f);
    }

    // ---- Part 5: who gets the free WPQ entries? -----------------------------------------
    {
        FILE* f = open_csv("shares.csv");
        fprintf(f, "threads_cha0,threads_cha1,waiting_cha0,waiting_cha1,writes_per_us_cha0,writes_per_us_cha1\n");
        printf("\npart 5, two CHAs write to the same full WPQ:\n%s\n", "threads on CHA 0, 1 | waiting (TOR + ingress) | writes/us");
        for (int n : {1, 2, 3, 6}) {
            Load l;
            l.gap = 0;
            for (int i = 0; i < n; ++i) l.threads.emplace_back(writer, std::ref(l), kCpus[i], part(by[0], i, n));
            l.threads.emplace_back(writer, std::ref(l), kCpus[n], by[1]);
            usleep(8000);
            const std::vector<double> t = chas.average(kTorWrites), q = chas.average(kIngress), r = chas.rate(kTorWriteInserts, 10);
            printf("%16d, %d | %10.1f %10.1f | %5.2f %5.2f\n", n, 1, t[0] + q[0], t[1] + q[1], r[0] * 1e-6, r[1] * 1e-6);
            fprintf(f, "%d,1,%.2f,%.2f,%.3f,%.3f\n", n, t[0] + q[0], t[1] + q[1], r[0] * 1e-6, r[1] * 1e-6);
        }
        fclose(f);
    }

#ifdef DDR5
    const char* const kOtherBankName = "DDR5, same sub-channel, other bank", *const kOtherChannelName = "DDR5, other channel", *const kOtherMemoryName = "HBM";
    char* other_memory = memory_on(4, 256UL << 20);
    const char* const kNotFull = "1 writer, 0.66 GB/s, not full";
#else
    const char* const kOtherBankName = "HBM, same pseudo-channel, other bank", *const kOtherChannelName = "HBM, other channel", *const kOtherMemoryName = "DDR5";
    char* other_memory = ddr;
    const char* const kNotFull = "1 writer, 1.0 GB/s, not full";
#endif
    // ---- Part 6: who waits? Reads of other cores, split by CHA --------------------------
    struct Target { const char* name; Lines hot, rest; bool l3; };
    std::vector<Target> targets;
    auto add = [&](const char* name, const Lines& l, bool l3) {
        Target t{name, {}, {}, l3};
        for (char* p : l) { const int k = cha_of(p); if (k == 0) t.hot.push_back(p); else if (k > 0) t.rest.push_back(p); }
        targets.push_back(t);
    };
    Lines x;
    for (size_t r = 0; r < 512; ++r) for (int b = 1; b < 16; ++b) x.push_back(lab.at(r, b));
    std::shuffle(x.begin(), x.end(), rng);
    add(kOtherBankName, x, false);
    for (char*& p : x) p = flip(p, kOtherChannel);
    add(kOtherChannelName, x, false);
    x.clear();
    for (int i = 0; i < 8000; ++i) x.push_back(other_memory + (rng() % (4UL << 20)) * 64);
    add(kOtherMemoryName, x, false);
    x.clear();
    for (size_t i = 0; i < (8UL << 20) / 64; ++i) x.push_back(cached + 64 * i);
    std::shuffle(x.begin(), x.end(), rng);
    add("L3 hit", x, true);

    char* far = memory_on(1, 8UL << 20);                // for a core of the next SNC cluster (CPU 12)
    Lines far_lines;
    for (size_t i = 0; i < (8UL << 20) / 64; ++i) far_lines.push_back(far + 64 * i);
    std::shuffle(far_lines.begin(), far_lines.end(), rng);

    struct Flood { const char* name; int threads; bool reads, all; int gap; };
    FILE* f = open_csv("victims.csv");
    fprintf(f, "flood,target,cha,p50_ns,p90_ns,p99_ns\n");
    FILE* g = open_csv("throughput.csv");
    fprintf(g, "flood,target,reads_per_us\n");
    printf("\npart 6, reads of another core: median, 90%%, 99%% latency (ns)\n");
    for (const Flood& w : std::vector<Flood>{{"idle", 0, false, false, 0}, {kNotFull, 1, false, false, kNotFullGap}, {"1 writer, one CHA", 1, false, false, 0}, {"4 writers, one CHA", 4, false, false, 0},
             {"1 writer, all CHAs", 1, false, true, 0}, {"4 writers, all CHAs", 4, false, true, 0}, {"1 reader, one CHA", 1, true, false, 0}, {"10 readers, one CHA", 10, true, false, 0}, {"10 readers, all CHAs", 10, true, true, 0}}) {
        Load l;
        l.gap = w.gap;
        for (int i = 0; i < w.threads; ++i) {
            const Lines y = part(w.all ? bank : by[0], i, w.threads);
            if (w.reads) l.threads.emplace_back(read_flood, std::ref(l), kCpus[i], y);
            else l.threads.emplace_back(writer, std::ref(l), kCpus[i], y);
        }
        usleep(8000);
        printf("%s (CHA 0: TOR %.1f, ingress %.1f)\n", w.name, chas.average(kTorCores)[0], chas.average(kIngress)[0]);
        pin(kProbeCpu);
        for (const Target& t : targets) {
            printf("  %-38s", t.name);
            if (t.l3) for (int pass = 0; pass < 2; ++pass) for (const Lines* y : {&t.hot, &t.rest}) for (char* p : *y) (void)*(volatile char*)p;
            for (const Lines* y : {&t.hot, &t.rest}) {
                std::vector<double> ns;
                const u64 end = __rdtsc() + u64(20e6 * ghz);
                for (size_t i = 0; __rdtsc() < end && (!t.l3 || i < y->size()); ++i) {
                    char* p = (*y)[i % y->size()];
                    ns.push_back(timed_load(p) / ghz);
                    if (!t.l3) _mm_clflush(p);
                }
                std::sort(ns.begin(), ns.end());
                printf(" | %s %5.0f %5.0f %5.0f", y == &t.hot ? "CHA 0" : "others", quantile(ns, .5), quantile(ns, .9), quantile(ns, .99));
                fprintf(f, "\"%s\",\"%s\",%s,%.1f,%.1f,%.1f\n", w.name, t.name, y == &t.hot ? "hot" : "others", quantile(ns, .5), quantile(ns, .9), quantile(ns, .99));
            }
            printf("\n");
        }
        {   // the same for a core of another SNC cluster, with its own L3 slices
            pin(12);
            std::vector<double> ns;
            for (int pass = 0; pass < 3; ++pass) for (char* p : far_lines) { const double c = timed_load(p) / ghz; if (pass == 2) ns.push_back(c); }
            std::sort(ns.begin(), ns.end());
            printf("  %-38s | %5.0f %5.0f %5.0f\n", "L3 hit, core of another cluster", quantile(ns, .5), quantile(ns, .9), quantile(ns, .99));
            fprintf(f, "\"%s\",L3 hit in another cluster,all,%.1f,%.1f,%.1f\n", w.name, quantile(ns, .5), quantile(ns, .9), quantile(ns, .99));
            pin(kProbeCpu);
        }
        printf("  one core, reads/us:");
        for (const Target& t : targets) {
            Lines y = t.hot;                            // lines of all CHAs, in random order
            y.insert(y.end(), t.rest.begin(), t.rest.end());
            std::shuffle(y.begin(), y.end(), rng);
            if (t.l3) for (int pass = 0; pass < 2; ++pass) for (char* p : y) (void)*(volatile char*)p;
            const u64 t0 = __rdtsc(), end = t0 + u64(25e6 * ghz);
            u64 done = 0;
            for (size_t i = 0; __rdtsc() < end; i = (i + 32) % (y.size() - 32), done += 32) {
                for (size_t k = 0; k < 32; ++k) (void)*(volatile char*)y[i + k];
                if (!t.l3) for (size_t k = 0; k < 32; ++k) _mm_clflush(y[i + k]);
            }
            const double r = done / ((__rdtsc() - t0) / ghz / 1e3);
            printf(" %s %.0f;", t.name, r);
            fprintf(g, "\"%s\",\"%s\",%.2f\n", w.name, t.name, r);
        }
        printf("\n");
    }
    fclose(f);
    fclose(g);
}
