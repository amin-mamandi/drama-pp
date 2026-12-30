// How fast does the harm start after a burst of writes to one bank, and how long does it last?
// Part 1: the latency of single L3 hits, against the time since the start of the burst.
// Part 2: writers with the same average rate, but with different burst sizes.
#include "../common/victim.h"

static inline void demote(char* p) { asm volatile(".byte 0x0f, 0x1c, 0x00" : : "a"(p)); }   // cldemote: L2 -> L3

struct Burster {
    std::atomic<bool> stop{false};
    std::atomic<u64> start{0}, bursts{0};
    std::thread thread;
    __attribute__((target("avx512f"), noinline)) void run(const Lines& l, int size, u64 period) {
        pin(kLoadCpus[0]);
        size_t i = 0;
        u64 next = __rdtsc();
        while (!stop) {
            while (__rdtsc() < next) _mm_pause();
            next = std::max<u64>(next + period, __rdtsc());
            start.store(__rdtsc(), std::memory_order_relaxed);
            for (int k = size; k > 0; --k) { write_line(l[i]); if (++i == l.size()) i = 0; }
            ++bursts;
            _mm_sfence();
        }
    }
    void go(const Lines& l, int size, u64 period) { thread = std::thread(&Burster::run, this, std::cref(l), size, period); }
    ~Burster() { stop = true; if (thread.joinable()) thread.join(); }
};

int main() {
    Lab lab = make_lab(kProbeCpu);
    const double ghz = tsc_ghz();
    const Chas chas(lab);
    const Victim victim(lab, ghz);
    std::vector<Lines> bank(2), hits(2);                            // [0]: one CHA, [1]: all ten
    {
        const ChaOf cha_of(chas);
        pin(kProbeCpu);
        bank[1] = random_lines(lab, 1);
        for (char* p : bank[1]) if (cha_of(p) == 0) bank[0].push_back(p);
        char* m = memory_of_node(0, kPage);
        for (int i = 0; i < 4000; ++i) {
            char* p = m + i * 64;
            const int k = cha_of(p);
            if (k >= 0 && hits[1].size() < 1000) hits[1].push_back(p);
            if (k == 0) hits[0].push_back(p);
        }
        std::mt19937_64 rng(1);
        for (Lines& l : hits) std::shuffle(l.begin(), l.end(), rng);
    }

    FILE* f = open_csv("timeline.csv");
    fprintf(f, "chas,burst,time_us,mean_ns,p50_ns,p90_ns,samples\n");
    FILE* g = open_csv("delay.csv");
    fprintf(g, "chas,burst,start_ns,end_us,slowest_ns\n");
    const double period = 100, step = .05;                          // us; a burst of 1024 takes one bank about 63 us
    printf("\npart 1, L3 hits after a burst, one burst per %.0f us. Slow: more than twice the idle median\n%4s %5s | %18s %16s %15s\n", period, "CHAs", "burst", "first slow hit, ns", "last slow hit, us", "slowest bin, ns");
    for (int all : {0, 1}) for (int size : {0, 32, 64, 96, 128, 192, 256, 512, 1024}) {
        Burster b;
        b.go(bank[all], size, u64(period * 1e3 * ghz));
        pin(kProbeCpu);
        const Lines& l = hits[all];
        for (char* p : l) _mm_clflush(p);
        for (char* p : l) { (void)*(volatile char*)p; demote(p); }
        usleep(2000);
        std::vector<std::vector<float>> bin(size_t(period / step));
        std::vector<double> begin;
        const u64 end = __rdtsc() + u64((all ? 1.2e9 : .6e9) * ghz);
        for (size_t i = 0; __rdtsc() < end; i = (i + 1) % l.size()) {
            const u64 s = b.start, t = __rdtsc();                   // the last burst that started before this read
            const double ns = timed_load(l[i]) / ghz;
            demote(l[i]);
            const u64 s2 = b.start;                                 // a burst that started during the read delays it too
            const double at = (double(t) - double(s)) / ghz / 1e3;
            if (s2 == s && at >= 0 && at < period && ns < 60000) bin[size_t(at / step)].push_back(float(ns));
        }
        double first = -1, last = -1, top = 0;
        for (size_t k = 0; k < bin.size(); ++k) {
            std::vector<double> v(bin[k].begin(), bin[k].end());
            if (v.size() < 20) continue;
            std::sort(v.begin(), v.end());
            const double mean = total(v) / v.size(), p50 = quantile(v, .5), p90 = quantile(v, .9), at = (k + .5) * step;
            fprintf(f, "%d,%d,%.3f,%.1f,%.1f,%.1f,%zu\n", all ? 10 : 1, size, at, mean, p50, p90, v.size());
            const double key = all ? mean : p50;                    // with ten CHAs, most reads meet one that is not full
            top = std::max(top, key);
            if (key > 78) { if (first < 0) first = k * step * 1e3; last = at + key * 1e-3; }
        }
        printf("%4d %5d | %18.0f %16.2f %15.0f\n", all ? 10 : 1, size, first, last, top);
        fprintf(g, "%d,%d,%.0f,%.2f,%.0f\n", all ? 10 : 1, size, first, last, top);
    }
    fclose(f);
    fclose(g);

    f = open_csv("same-rate.csv");
    fprintf(f, "average_gbps,burst,write_gbps,l3_hits,other_memory\n");
    printf("\npart 2, one writer, all CHAs, same average rate\n%7s %5s | %6s | %8s %s\n", "average", "burst", "GB/s", "L3 hits", kOtherMemory);
    printf("   idle       |        | %8.1f %.1f\n", victim.rate(victim.targets[0]), victim.rate(victim.targets[1]));
    for (double average : {1., .5, .25}) for (int size : {16, 32, 64, 96, 128, 192, 256, 512, 1024, 2048}) {
        Burster b;
        b.go(bank[1], size, u64(size * gap_for(average, ghz)));
        usleep(5000);
        const double gb = rates({{lab.unit, kInserts[lab.pch]}}, 20)[0] * 64e-9;
        const double h = victim.rate(victim.targets[0]), o = victim.rate(victim.targets[1]);
        printf("%7.2f %5d | %6.3f | %8.1f %.1f\n", average, size, gb, h, o);
        fprintf(f, "%.2f,%d,%.4f,%.2f,%.2f\n", average, size, gb, h, o);
    }
    fclose(f);
}
