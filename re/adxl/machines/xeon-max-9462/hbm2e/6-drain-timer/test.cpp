// What sets the time between drains at low write rates: refresh, a free-running
// timer, or the age of the oldest write?
#include "../common/lab.h"

int main() {
    Lab lab = make_lab(kProbeCpu);
    const double ghz = tsc_ghz();
    const size_t parts = kReaderCpus.size() + 2;
    const int all = int(kReaderCpus.size());

    // Part 1: refresh as seen by single reads to one bank, on an idle channel.
    {
        Lines l;
        for (size_t r = 0; r < 256; ++r) l.push_back(lab.at(r, 0));
        const std::vector<Sample> s = probe(l, 400000);
        std::vector<double> ns;
        for (const Sample& x : s) ns.push_back(x.cycles / ghz);
        std::vector<double> sorted = ns;
        std::sort(sorted.begin(), sorted.end());
        const double limit = quantile(sorted, .5) + 50;
        FILE* f = open_csv("refresh-gaps.csv");
        fprintf(f, "time_between_slow_reads_us\n");
        std::vector<double> gaps;
        u64 last = 0;
        for (size_t i = 0; i < s.size(); ++i) if (ns[i] > limit) {
            if (last) { const double g = (s[i].when - last) / ghz / 1e3; if (g > 0.5) { gaps.push_back(g); fprintf(f, "%.3f\n", g); } }
            last = s[i].when;
        }
        fclose(f);
        std::vector<double> in;
        for (double g : gaps) if (g < 6) in.push_back(g);
        printf("idle reads to one bank: median %.0f ns, %.1f%% are slower than %.0f ns; median time between slow reads %.2f us\n",
               quantile(sorted, .5), 100.0 * gaps.size() / s.size(), limit, median(in));
    }

    // Part 2: time in the queue against the write rate, with reads pending.
    Load load;
    load.threads.emplace_back(writer, std::ref(load), kWriterCpu[0], lab.lines(0, parts));
    for (int i = 0; i < all; ++i) load.threads.emplace_back(reader, std::ref(load), i, kReaderCpus[i], lab.lines(i + 1, parts));
    FILE* f = open_csv("residence.csv");
    fprintf(f, "readers,gap_cycles,time_between_writes_us,read_gbps,reads_pending,average_wpq,time_in_queue_us,queue_nonempty_period_us,refresh_per_bank_us\n");
    printf("\n%7s %11s | %7s %7s %7s | %11s %17s | %s\n", "readers", "us per write", "rd GB/s", "RPQ>0", "WPQ", "us in queue", "us between fills", "us between refreshes of one bank");
    for (int readers : {0, 6, 9, all})
        for (int gap : {200000, 100000, 50000, 25000, 15000, 10000, 5000, 2500, 1200, 600, 400, 250}) {
            load.readers = readers;
            load.gap = gap;
            usleep(3000);
            const int ms = gap >= 10000 ? 150 : 40;
            const double hclk = rates({{lab.unit, kHclk}}, 10)[0];
            const std::vector<double> s = rates({{lab.unit, kInserts[lab.pch]}, {lab.unit, kOccupancy[lab.pch]}, {lab.unit, kReadInserts[lab.pch]}, {lab.unit, kOccupancy[lab.pch] | at_least(1) | kEdge}}, ms);
            const std::vector<double> t = rates({{lab.unit, kReadOccupancy[lab.pch] | at_least(1)}, {lab.unit, kRefresh[lab.pch]}}, 20);
            const double in_queue = s[1] / hclk / s[0] * 1e6, period = 1e6 / s[3], refresh = kRefreshGroups * 1e6 / t[1];
            printf("%7d %11.2f | %7.2f %6.1f%% %7.2f | %11.2f %17.2f | %.3f\n", readers, 1e6 / s[0], s[2] * 64e-9, 100 * t[0] / hclk, s[1] / hclk, in_queue, period, refresh);
            fprintf(f, "%d,%d,%.4f,%.3f,%.4f,%.3f,%.4f,%.4f,%.4f\n", readers, gap, 1e6 / s[0], s[2] * 64e-9, t[0] / hclk, s[1] / hclk, in_queue, period, refresh);
        }
    fclose(f);
}
