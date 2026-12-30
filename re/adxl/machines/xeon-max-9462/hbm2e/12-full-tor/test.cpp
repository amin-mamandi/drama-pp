// A CHA with a full TOR: do the reject counters of its ingress queue say so, and can
// other request types still get an entry?
#include "../10-core-to-wpq/cha.h"

static const std::vector<int> kFloodCpus = {1, 2, 3, 5, 0, 33, 34, 35}, kEvictCpus = {6, 7, 37, 38, 39, 32};

struct Reason { u64 event; int bit; const char* name; };
static std::vector<Reason> reasons() {
    static const char* const set0[] = {"AD REQ credit", "AD RSP credit", "BL RSP credit", "BL WB credit", "BL NCB credit", "BL NCS credit", "AK", "IV"};
    static const char* const set1[] = {"ANY0", "HA", "LLC victim", "SF victim", "victim", "LLC or SF way", "allow snoop", "same address"};
    std::vector<Reason> r;
    for (int b = 0; b < 8; ++b) { r.push_back({0x18, b, set0[b]}); r.push_back({0x19, b, set1[b]}); }
    return r;
}

// Dirty lines leave the L2 cache: store to many lines. A few of them belong to the tested CHA.
static void evictor(Load& load, int cpu, const Lines& hot, const Lines& rest, size_t start) {
    pin(cpu);
    for (size_t h = start, q = start * 8; !load.stop; ++h) {
        for (int k = 0; k < 8; ++k) *(volatile char*)rest[q++ % rest.size()] = 1;
        *(volatile char*)hot[h % hot.size()] = 1;
    }
}

int main() {
    Lab lab = make_lab(kProbeCpu);
    const Chas chas(lab);
    const Unit cha = chas.units[0];
    const ChaOf cha_of(chas);
    pin(kProbeCpu);
    std::mt19937_64 rng(1);
    Lines bank, hot, rest;                              // lines of the bank in this CHA; lines to evict, in this CHA and in others
    for (size_t r = 0; r < lab.rows.size(); ++r) for (int c = 0; c < 16; ++c) if (cha_of(lab.at(r, 0, c)) == 0) bank.push_back(lab.at(r, 0, c));
    std::shuffle(bank.begin(), bank.end(), rng);
    char* other = allocate(64UL << 20);
    for (int i = 0; i < 120000; ++i) {
        char* p = other + (rng() % (1UL << 20)) * 64;
        const int k = cha_of(p);
        if (k == 0) hot.push_back(p); else if (k > 0) rest.push_back(p);
    }

    struct Case { const char* name; int writers, readers, gap, evictors; };
    FILE* f = open_csv("rejects.csv");
    fprintf(f, "case,tor,ingress,inserts_per_us,rejected_per_us");
    for (const Reason& r : reasons()) fprintf(f, ",%s", r.name);
    fprintf(f, "\n");
    FILE* g = open_csv("levels.csv");
    fprintf(g, "case,requests,level,share_of_cycles\n");
    struct Kind { const char* name; u64 umask; };
    const std::vector<Kind> kinds = {{"all", 0xc001ffff}, {"cores", 0xc001ff01}, {"non-temporal writes", 0xc867ff01}};
    for (const Case& c : std::vector<Case>{{"idle", 0, 0, 0, 0}, {"1 writer, not full", 1, 0, kNotFullGap, 0}, {"4 writers", 4, 0, 0, 0}, {"8 readers", 0, 8, 0, 0},
             {"6 evictors", 0, 0, 0, 6}, {"4 writers, 1 evictor", 4, 0, 0, 1}, {"4 writers, 6 evictors", 4, 0, 0, 6}}) {
        Load l;
        l.gap = c.gap;
        l.readers = c.readers;
        const int n = c.writers + c.readers;
        for (int i = 0; i < n; ++i) {
            Lines y;
            for (size_t k = i; k < bank.size(); k += n) y.push_back(bank[k]);
            if (c.writers) l.threads.emplace_back(writer, std::ref(l), kFloodCpus[i], y);
            else l.threads.emplace_back(reader, std::ref(l), i, kFloodCpus[i], y);
        }
        for (int i = 0; i < c.evictors; ++i) l.threads.emplace_back(evictor, std::ref(l), kEvictCpus[i], std::cref(hot), std::cref(rest), size_t(i) * 1500);
        usleep(20000);
        auto rate = [&](u64 e, int ms = 10) { return rates({{cha, e}}, ms)[0]; };
        const double clock = rate(kChaClock);
        const double tor = rate(cha_event(0x36, 0xc001ffff)) / clock, in = rate(kIngress) / clock, ins = rate(0x0113) * 1e-6, rej = rate(0x0213) * 1e-6;
        printf("\n%s: TOR %.1f, ingress %.1f, requests/us %.1f, rejected/us %.2f\n  reasons (per us):", c.name, tor, in, ins, rej);
        fprintf(f, "\"%s\",%.2f,%.2f,%.3f,%.3f", c.name, tor, in, ins, rej);
        for (const Reason& r : reasons()) {
            const double x = rate(r.event | (1u << r.bit) << 8, 5) * 1e-6;
            if (x > 0.005) printf(" %s %.2f;", r.name, x);
            fprintf(f, ",%.3f", x);
        }
        fprintf(f, "\n");
        printf("\n  TOR inserts/us: writebacks of dirty lines %.2f, of clean lines %.2f, full-line writes %.2f, stores (RFO) %.2f, L3 evictions %.2f\n", rate(cha_event(0x35, 0xcc27ff01)) * 1e-6,
               rate(cha_event(0x35, 0xcc3fff01)) * 1e-6, rate(kTorWriteInserts) * 1e-6, rate(cha_event(0x35, 0xc807ff01)) * 1e-6, rate(cha_event(0x35, 0xc001ff02)) * 1e-6);
        for (const Kind& k : kinds) {
            printf("  at least N entries, %-20s", k.name);
            for (int level = 1; level <= kMaxLevel; ++level) {
                const double x = rate(cha_event(0x36, k.umask) | at_least(level), level >= 25 ? 20 : 2) / clock;
                fprintf(g, "\"%s\",%s,%d,%.7f\n", c.name, k.name, level, x);
                if (level >= 25) printf(" %d: %.4f%%", level, 100 * x);
            }
            printf("\n");
        }
    }
    fclose(f);
    fclose(g);
}
