// An L3 hit is slow while writers flood one HBM bank. Where does it wait: in the TOR of
// the CHA, or in the ingress queue before it?
//
// One core reads lines that are in L3, one at a time. The TOR counters for L3-hit reads
// give the time in the TOR (entries in use / requests). The rest of the extra latency is
// spent before the TOR.
#include <numaif.h>
#include "../10-core-to-wpq/cha.h"

static const std::vector<int> kWriters = {1, 2, 3, 5};
static const u64 kHitInserts = cha_event(0x35, 0xc817fd01), kHitOccupancy = cha_event(0x36, 0xc817fd01);    // IA_HIT_DRD
static const double kDrainNs = kBankNs;                 // a full bank takes one write in this time (test 10)

static inline void demote(char* p) { asm volatile(".byte 0x0f, 0x1c, 0x00" : : "a"(p)); }   // cldemote: L2 -> L3
static double sum(const std::vector<double>& v) { double s = 0; for (double x : v) s += x; return s; }

struct Probe {
    std::atomic<bool> stop{false}, record{false};
    std::atomic<u64> loads{0};
    std::vector<double> ns;
};

static void read_hits(Probe& s, const Lines& lines, double ghz) {
    pin(kProbeCpu);
    for (char* p : lines) _mm_clflush(p);
    for (char* p : lines) { (void)*(volatile char*)p; demote(p); }
    for (size_t i = 0; !s.stop; i = (i + 1) % lines.size()) {
        const unsigned c = timed_load(lines[i]);
        demote(lines[i]);
        for (int k = 0; k < 8; ++k) _mm_pause();
        if (s.record && s.ns.size() < s.ns.capacity()) s.ns.push_back(c / ghz);
        ++s.loads;
    }
}

int main() {
    Lab lab = make_lab(kProbeCpu);
    const double ghz = tsc_ghz();
    const Chas chas(lab);
    std::vector<Lines> bank(2), hits(2);                // [0]: lines of one CHA, [1]: of all ten
    {
        const ChaOf cha_of(chas);
        pin(kProbeCpu);
        for (size_t r = 0; r < lab.rows.size(); ++r) for (int c = 0; c < 16; ++c) {
            char* p = lab.at(r, 0, c);
            const int k = cha_of(p);
            if (k >= 0) bank[1].push_back(p);
            if (k == 0) bank[0].push_back(p);
        }
        void* m = mmap(nullptr, kPage, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_HUGETLB | (21 << 26), -1, 0);
        unsigned long node = 1;                         // DDR5 of node 0
        if (m == MAP_FAILED || syscall(SYS_mbind, m, kPage, MPOL_BIND, &node, 64, 0)) die("no huge page on node 0");
        memset(m, 1, kPage);
        for (int i = 0; i < 4000; ++i) {
            char* p = static_cast<char*>(m) + i * 64;
            const int k = cha_of(p);
            if (k >= 0 && hits[1].size() < 1000) hits[1].push_back(p);
            if (k == 0) hits[0].push_back(p);
        }
    }
    pin(12);                                            // another cluster: do not disturb the reader
    std::mt19937_64 rng(1);
    for (auto* v : {&bank, &hits}) for (Lines& l : *v) std::shuffle(l.begin(), l.end(), rng);

    FILE* f = open_csv("hits.csv");
    fprintf(f, "chas,writers,write_gbps,tor,ingress,loads_per_us,hits_per_us,mean_ns,p50_ns,p99_ns,tor_ns,before_tor_ns,expected_ns,quiet_windows\n");
    printf("\n%4s %7s %5s | %5s %7s | %8s %8s | %7s %7s %7s | %8s %10s %9s\n", "CHAs", "writers", "GB/s", "TOR", "ingress", "loads/us", "hits/us", "mean", "median", "99%", "in TOR", "before TOR", "expected");
    struct Case { int all, writers, gap; };
    double idle[2] = {0, 0}, idle_tor[2] = {0, 0};
    for (const Case& c : std::vector<Case>{{0, 0, 0}, {0, 1, kNotFullGap}, {0, 1, 0}, {0, 2, 0}, {0, 3, 0}, {0, 4, 0}, {1, 0, 0}, {1, 1, kNotFullGap}, {1, 1, 0}, {1, 2, 0}, {1, 4, 0}}) {
        Load l;
        l.gap = c.gap;
        for (int i = 0; i < c.writers; ++i) {
            Lines y;
            for (size_t k = i; k < bank[c.all].size(); k += c.writers) y.push_back(bank[c.all][k]);
            l.threads.emplace_back(writer, std::ref(l), kWriters[i], y);
        }
        Probe s;
        s.ns.reserve(4000000);
        std::thread t(read_hits, std::ref(s), std::cref(hits[c.all]), ghz);
        usleep(20000);
        // Short windows. Each reads the L3-hit counter and one occupancy counter (a CHA can count only one
        // occupancy at a time). L3 hits of other programs also count, so keep only the windows in which the
        // CHAs count about as many hits as the reader made.
        const double clock = rates({{chas.units[0], kChaClock}}, 10)[0];
        const size_t n_cha = c.all ? chas.units.size() : 1;
        s.record = true;
        const int us = c.all ? 3000 : 1500;                 // length of a window
        const double foreign = c.all ? .06 : 0;             // allowed L3 hits of other programs, per us
        double value[3], inserts = 0, loads = 0, seconds = 0;
        int kept[3] = {0, 0, 0};
        for (int e = 0; e < 3; ++e) {
            std::vector<int> fd;
            for (size_t k = 0; k < n_cha; ++k) for (u64 x : {kHitInserts, e == 0 ? kHitOccupancy : e == 1 ? kTorCores : kIngress}) fd.push_back(open_counter(chas.units[k], x));
            auto now = [&] {
                std::vector<double> x(2);
                for (size_t i = 0; i < fd.size(); ++i) {
                    u64 v[3];
                    if (read(fd[i], v, 24) != 24) die("counter read failed");
                    if (v[1] != v[2]) die("a counter did not run all the time");
                    x[i % 2] += double(v[0]);
                }
                x.push_back(double(s.loads));
                x.push_back(__rdtsc() / ghz * 1e-9);
                return x;
            };
            double sum_e = 0, sum_t = 0;
            for (int w = 0; w < 80; ++w) {
                const std::vector<double> a = now();
                usleep(us);
                const std::vector<double> b = now();
                if (std::abs((b[0] - a[0]) - (b[2] - a[2])) > .05 * (b[2] - a[2]) + foreign * us) continue;
                ++kept[e];
                sum_e += b[1] - a[1];
                sum_t += b[3] - a[3];
                inserts += b[0] - a[0];
                loads += b[2] - a[2];
                seconds += b[3] - a[3];
            }
            value[e] = sum_e / sum_t / clock;
            for (int x : fd) close(x);
        }
        s.record = false;
        const double gb = rates({{lab.unit, kInserts[lab.pch]}}, 20)[0] * 64e-9;
        const int quiet = *std::min_element(kept, kept + 3);
        inserts /= seconds;
        loads /= seconds;
        const double entries = value[0], tor = value[1], ingress = value[2];
        if (quiet < 8) printf("  only %d quiet windows in the next line\n", quiet);
        s.stop = true;
        t.join();
        std::vector<double> ns;
        for (double x : s.ns) if (x < 30000) ns.push_back(x);       // longer: the reader was interrupted
        std::sort(ns.begin(), ns.end());
        const double mean = sum(ns) / ns.size(), in_tor = entries / inserts * 1e9;
        if (!c.writers) { idle[c.all] = mean; idle_tor[c.all] = in_tor; }
        const double before = (mean - idle[c.all]) - (in_tor - idle_tor[c.all]);
        // Requests ahead of the read: the average of the queue without the read itself.
        const double ahead = ingress - inserts * std::max(before, 0.) * 1e-9, expected = c.all ? 0 : ahead * kDrainNs;
        printf("%4d %7d %5.2f | %5.1f %7.1f | %8.2f %8.2f | %7.0f %7.0f %7.0f | %8.1f %10.0f ", c.all ? 10 : 1, c.writers, gb, tor, ingress, loads * 1e-6, inserts * 1e-6, mean, quantile(ns, .5), quantile(ns, .99), in_tor, before);
        if (c.all || !tor || gb < kFullGbps) printf("%9s   (%d windows)\n", "-", quiet); else printf("%9.0f   (%d windows)\n", expected, quiet);
        fprintf(f, "%d,%d,%.3f,%.2f,%.2f,%.3f,%.3f,%.1f,%.1f,%.1f,%.2f,%.1f,", c.all ? 10 : 1, c.writers, gb, tor, ingress, loads * 1e-6, inserts * 1e-6, mean, quantile(ns, .5), quantile(ns, .99), in_tor, before);
        if (c.all || gb < kFullGbps) fprintf(f, ",%d\n", quiet); else fprintf(f, "%.1f,%d\n", expected, quiet);
    }
    fclose(f);
}
