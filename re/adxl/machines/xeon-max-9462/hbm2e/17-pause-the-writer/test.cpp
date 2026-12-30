// Does a short pause of the writers protect the victim, and what does it cost the writers?
//   monitor: a thread reads the level of the write queue and stops the writers for a fixed time when it is
//            high. This is a real feedback loop in software, so it reacts slowly.
//   fast:    each writer computes the backlog of the bank from its own writes and the speed of the bank, and
//            stops itself. This stands for hardware that sees the backlog without a delay.
//   paced:   the writers send at a fixed rate.
#include <memory>
#include "../common/victim.h"

struct Monitor {
    std::atomic<bool> hold{false}, stop{false};
    std::atomic<u64> stops{0}, polls{0};
    std::thread thread;
    void start(const Lab& lab, double level, double pause_us, double ghz, double hclk_per_cycle) {
        thread = std::thread([=, &lab] {
            pin(0);                                                 // the kernel reads uncore counters on this CPU, so no interrupt to another one
            const int fd = open_counter(lab.unit, kOccupancy[lab.pch]);
            u64 v[3], last = 0, when = 0;
            auto sample = [&] { if (read(fd, v, 24) != 24) die("counter read failed"); last = v[0]; when = __rdtsc(); };
            sample();
            while (!stop) {
                const u64 a = last, t = when;
                sample();
                ++polls;
                if ((last - a) / ((when - t) * hclk_per_cycle) < level) continue;
                hold = true;
                spin(u64(pause_us * 1e3 * ghz));
                hold = false;
                ++stops;
                sample();
            }
            close(fd);
        });
    }
    ~Monitor() { stop = true; if (thread.joinable()) thread.join(); hold = false; }
};

int main() {
    Lab lab = make_lab(kProbeCpu);
    const double ghz = tsc_ghz();
    const Chas chas(lab);
    const Victim victim(lab, ghz);
    const Lines bank = random_lines(lab, 1);
    const double hclk = rates({{lab.unit, kHclk}}, 50)[0] / (ghz * 1e9);
    FILE* f = open_csv("pause.csv");
    fprintf(f, "kind,writers,level,pause_us,offered_gbps,write_gbps,stops_per_ms,poll_us,wpq,tor,ingress,l3_hits,other_memory,other_channel\n");
    printf("\n%-7s %7s %5s %8s %7s | %6s %8s %7s | %5s %6s %7s | %8s %6s %s\n", "kind", "writers", "level", "pause us", "offered", "GB/s", "stops/ms", "poll us", "WPQ", "TOR", "ingress", "L3 hits", kOtherMemory, "other channel");
    auto run = [&](const char* kind, int n, double level, double pause, double offered) {
        const bool monitor = !strcmp(kind, "monitor"), fast = !strcmp(kind, "fast");
        Monitor m;
        std::vector<std::unique_ptr<Writer>> w;
        for (int i = 0; i < n; ++i) { 
            w.emplace_back(new Writer);
            if (fast) { w[i]->limit = level / n; w[i]->pause = pause * 1e3 * ghz; w[i]->drain = kBankNs * ghz * n; }
            w[i]->start(kLoadCpus[i], every(bank, i, n), offered > 0 ? gap_for(offered / n, ghz) : 0, monitor ? &m.hold : nullptr);
        }
        if (monitor) m.start(lab, level, pause, ghz, hclk);
        usleep(10000);
        const Queues q = queues(lab, chas);
        const u64 s0 = m.stops, p0 = m.polls, t0 = __rdtsc();
        u64 w0 = 0, w1 = 0;
        for (auto& x : w) w0 += x->written;
        const std::vector<double> v = victim.rates_of_all();
        for (auto& x : w) w1 += x->written;
        const double us = (__rdtsc() - t0) / ghz / 1e3, gb = (w1 - w0) * 64e-3 / us;
        const double stops = (m.stops - s0) / us * 1e3, poll = m.polls > p0 ? (us - (m.stops - s0) * pause) / (m.polls - p0) : 0;
        printf("%-7s %7d %5.0f %8.1f %7.2f | %6.3f %8.1f %7.2f | %5.1f %6.1f %7.1f | %8.1f %6.1f %.1f\n", kind, n, level, pause, offered, gb, stops, poll, q.wpq, q.tor, q.ingress, v[0], v[1], v[2]);
        fprintf(f, "%s,%d,%.0f,%.1f,%.2f,%.4f,%.2f,%.3f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f\n", kind, n, level, pause, offered, gb, stops, poll, q.wpq, q.tor, q.ingress, v[0], v[1], v[2]);
    };
    run("idle", 0, 0, 0, 0);
    for (int n : {1, 4}) {
        run("none", n, 0, 0, 0);
        for (double pause : {2., 5., 10., 15., 20., 30., 50., 100.}) run("monitor", n, 48, pause, 0);
        for (double level : {32., 64., 128., 256.}) for (double pause : {.5, 1., 2., 4., 8., 16., 32.}) run("fast", n, level, pause, 0);
        for (double offered : {.6, .7, .8, .9, .95, 1., 1.02, 1.04, 1.06}) run("paced", n, 0, 0, offered);
    }
    fclose(f);
}
