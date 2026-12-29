// Are row hits served before older row misses, and is there a limit?
//
// Up to 8 threads read lines of ONE open row (row hits), while a probe reads other
// rows of the same bank, one at a time. Controls: the same threads read random rows
// of that bank, or one row of another bank.
#include "../common/lab.h"

// A few reads in flight, each line flushed and fenced before its next read.
__attribute__((target("clflushopt"), noinline))
static void stream(Load& load, int id, int cpu, const std::atomic<const Lines*>& mine) {
    pin(cpu);
    size_t i = 0;
    while (!load.stop.load(std::memory_order_relaxed)) {
        const Lines* l = mine.load();
        if (id >= load.readers.load(std::memory_order_relaxed) || !l) { _mm_pause(); continue; }
        const size_t n = 2;                             // two lines per round
        for (size_t k = 0; k < n; ++k) (void)*(volatile char*)(*l)[(i + k) % l->size()];
        _mm_lfence();
        for (size_t k = 0; k < n; ++k) _mm_clflushopt((*l)[(i + k) % l->size()]);
        _mm_mfence();
        i += n;
    }
}

int main() {
    Lab lab = make_lab(kProbeCpu);
    const double ghz = tsc_ghz();
    const std::vector<int> cpus = {0, 2, 3, 5, 6, 7, 1, 32};
    const char* names[] = {"one_open_row", "random_rows", "other_bank"};
    std::vector<std::vector<Lines>> lines(3, std::vector<Lines>(8));
    for (size_t t = 0; t < 8; ++t) {
        for (size_t c = 2 * t; c < 2 * t + 2; ++c) {     // two of the 16 lines per thread
            lines[0][t].push_back(lab.at(0, 0, c));
            lines[2][t].push_back(lab.at(0, 5, c));
        }
        for (size_t r = 16 + t; r < 256; r += 8) lines[1][t].push_back(lab.at(r, 0, 2 * t));
        std::mt19937_64 rng(t);
        std::shuffle(lines[1][t].begin(), lines[1][t].end(), rng);
    }
    std::vector<std::atomic<const Lines*>> now(8);      // must outlive the threads of load
    Load load;
    for (auto& n : now) n = nullptr;
    for (size_t t = 0; t < 8; ++t) load.threads.emplace_back(stream, std::ref(load), int(t), cpus[t], std::cref(now[t]));
    Lines rows;
    for (size_t r = 256; r < 512; ++r) rows.push_back(lab.at(r, 0, r % 16));

    FILE* f = open_csv("latency.csv");
    fprintf(f, "stream,threads,probe,stream_reads_per_us,reads_per_activation,average_rpq,mean_ns,p50_ns,p90_ns,p99_ns,p99_9_ns,stream_reads_per_probe\n");
    printf("%-13s %7s %5s | %8s %9s %5s | %6s %6s %6s %6s %6s ns | stream reads per probe read\n", "stream", "threads", "probe", "reads/us", "reads/ACT", "RPQ", "mean", "p50", "p90", "p99", "p99.9");
    for (int kind = 0; kind < 3; ++kind)
        for (int n : {0, 1, 2, 4, 6, 8})
            for (int probing : {0, 1}) {
                if (!n && (!probing || kind)) continue;
                load.readers = 0;
                usleep(1000);
                for (size_t t = 0; t < 8; ++t) now[t] = &lines[kind][t];
                load.readers = n;
                usleep(2000);
                std::vector<double> r, ns;
                std::atomic<bool> done(false);
                std::vector<Sample> s;
                u64 t0 = __rdtsc(), t1 = t0;
                std::thread counters([&] {
                    pin(38);
                    usleep(2000);
                    r = rates({{lab.unit, kReadInserts[lab.pch]}, {lab.unit, kActAll}, {lab.unit, kReadOccupancy[lab.pch]}, {lab.unit, kHclk}}, 15);
                    done = true;
                });
                pin(kProbeCpu);
                while (!done) {
                    if (!probing) { usleep(1000); continue; }
                    const std::vector<Sample> x = probe(rows, 5000);
                    s.insert(s.end(), x.begin(), x.end());
                }
                t1 = __rdtsc();
                counters.join();
                double mean = 0, q[4] = {0, 0, 0, 0}, per_probe = 0;
                if (probing) {
                    for (const Sample& x : s) if (x.cycles < 30000 * ghz) { ns.push_back(x.cycles / ghz); mean += ns.back(); }
                    mean /= ns.size();
                    std::sort(ns.begin(), ns.end());
                    q[0] = quantile(ns, .5); q[1] = quantile(ns, .9); q[2] = quantile(ns, .99); q[3] = quantile(ns, .999);
                    per_probe = (r[0] * 1e-6) / (s.size() / ((t1 - t0) / ghz / 1e3)) - 1;
                }
                printf("%-13s %7d %5d | %8.1f %9.2f %5.1f | %6.0f %6.0f %6.0f %6.0f %6.0f    | %.1f\n", names[kind], n, probing, r[0] * 1e-6, r[0] / r[1], r[2] / r[3], mean, q[0], q[1], q[2], q[3], per_probe);
                fprintf(f, "%s,%d,%d,%.2f,%.3f,%.2f,%.1f,%.1f,%.1f,%.1f,%.1f,%.2f\n", names[kind], n, probing, r[0] * 1e-6, r[0] / r[1], r[2] / r[3], mean, q[0], q[1], q[2], q[3], per_probe);
            }
    fclose(f);
}
