// CHA counters, and the CHA (home agent and L3 slice) that each line belongs to.
#ifndef CHA_H
#define CHA_H
#define LAB_GB 7         // DDR5 only: leave some of the 8 GiB of huge pages for the other memory of these tests
#include "../common/lab.h"

// CHA events have a long umask: bits 0-7 go to config bits 8-15, the rest to bits 32 up.
static inline u64 cha_event(u64 event, u64 umask) { return event | (umask & 255) << 8 | (umask >> 8) << 32; }
static const u64 kChaClock = 0x01;
static const u64 kTorWrites = cha_event(0x36, 0xc867ff01);          // TOR_OCCUPANCY.IA_WCILF: full-line non-temporal writes
static const u64 kTorWriteInserts = cha_event(0x35, 0xc867ff01);    // TOR_INSERTS.IA_WCILF
static const u64 kTorCores = cha_event(0x36, 0xc001ff01);           // TOR_OCCUPANCY.IA: all requests of cores
static const u64 kIngress = 0x0111;                                 // RXC_OCCUPANCY.IRQ of earlier Xeons; not in the list for this CPU
static const int kMaxLevel = 31;                                    // the threshold field of CHA counters has 5 bits

// One bank with random rows takes one write per kBankNs. At kNotFullGap cycles between
// writes, one writer stays a little below that rate, so the WPQ does not stay full.
#ifdef DDR5
static const double kBankNs = 91.5, kFullGbps = 0.68;
static const int kNotFullGap = 262;
#else
static const double kBankNs = 61, kFullGbps = 1.03;
static const int kNotFullGap = 175;
#endif

struct Chas {
    std::vector<Unit> units;                                        // those that get lines of this node
    explicit Chas(const Lab& lab) {
        const std::vector<Unit> all = find_units("uncore_cha");
        Load l;
        l.gap = 200;
        l.threads.emplace_back(writer, std::ref(l), kWriterCpu[0], lab.lines(0, 1));
        usleep(2000);
        const std::vector<double> r = rate_of(all, kTorWriteInserts, 20);
        double total = 0;
        for (double x : r) total += x;
        for (size_t i = 0; i < all.size(); ++i) if (r[i] > 0.02 * total) units.push_back(all[i]);
        printf("%zu of %zu CHAs serve the lines of this node\n", units.size(), all.size());
    }
    static std::vector<double> rate_of(const std::vector<Unit>& us, u64 event, int ms) {
        std::vector<std::pair<Unit, u64>> e;
        for (const Unit& u : us) e.push_back({u, event});
        return rates(e, ms);
    }
    std::vector<double> rate(u64 event, int ms = 5) const { return rate_of(units, event, ms); }
    std::vector<double> average(u64 event, int ms = 5) const {      // entries in use
        std::vector<double> a = rate(event, ms), c = rate(kChaClock, 2);
        for (size_t i = 0; i < a.size(); ++i) a[i] /= c[i];
        return a;
    }
};

// Write a line many times and see which CHA counts it. No physical address needed.
class ChaOf {
    std::vector<int> fd;
public:
    explicit ChaOf(const Chas& c) { for (const Unit& u : c.units) fd.push_back(open_counter(u, kTorWriteInserts)); }
    ~ChaOf() { for (int f : fd) close(f); }
    int operator()(char* p) const {
        std::vector<u64> before;
        u64 v[3], top = 0, sum = 0;
        for (int f : fd) { if (read(f, v, 24) != 24) die("counter read failed"); before.push_back(v[0]); }
        for (int i = 0; i < 60; ++i) { write_line(p); _mm_sfence(); }
        int best = -1;
        for (size_t i = 0; i < fd.size(); ++i) {
            if (read(fd[i], v, 24) != 24) die("counter read failed");
            const u64 d = v[0] - before[i];
            sum += d;
            if (d > top) { top = d; best = int(i); }
        }
        return top >= 50 && top * 10 > sum * 8 ? best : -1;
    }
};
#endif
