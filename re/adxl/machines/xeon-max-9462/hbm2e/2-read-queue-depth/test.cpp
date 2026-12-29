// How many reads can wait in the read pending queue (RPQ) of one pseudo-channel?
#include "../common/lab.h"

int main() {
    Lab lab = make_lab(kProbeCpu);
    std::vector<int> cpus = kReaderCpus;
    for (int c : {1, 33, 36}) cpus.push_back(c);        // 15 readers; the main thread only reads counters
    FILE* f = open_csv("levels.csv");
    fprintf(f, "banks,readers,read_gbps,average,level,share_of_cycles\n");
    printf("%5s %7s %9s %8s %8s %8s\n", "banks", "readers", "read GB/s", "average", "maximum", "share at maximum");
    for (int banks : {1, 2, 4, 8, 32}) {
        Load load;
        for (size_t i = 0; i < cpus.size(); ++i) {
            Lines l;
            for (size_t r = i; r < lab.rows.size(); r += cpus.size())
                for (int b = 0; b < banks; ++b) for (int c = 0; c < (32 / banks > 16 ? 16 : 32 / banks); ++c) l.push_back(lab.at(r, b, c));
            std::mt19937_64 rng(i);
            std::shuffle(l.begin(), l.end(), rng);
            load.threads.emplace_back(reader, std::ref(load), int(i), cpus[i], l);
        }
        for (int n : {1, 2, 4, 8, 15}) {
            load.readers = n;
            usleep(5000);
            const std::vector<double> s = rates({{lab.unit, kReadInserts[lab.pch]}, {lab.unit, kReadOccupancy[lab.pch]}, {lab.unit, kHclk}}, 30);
            int top = 0;
            double at_top = 0;
            for (int level = 1; level <= 80; ++level) {
                const double x = rates({{lab.unit, kReadOccupancy[lab.pch] | at_least(level)}}, 4)[0] / s[2];
                fprintf(f, "%d,%d,%.3f,%.2f,%d,%.7f\n", banks, n, s[0] * 64e-9, s[1] / s[2], level, x);
                if (x > 0) { top = level; at_top = x; }
            }
            printf("%5d %7d %9.2f %8.1f %8d %.5f%%\n", banks, n, s[0] * 64e-9, s[1] / s[2], top, 100 * at_top);
        }
    }
    fclose(f);
}
