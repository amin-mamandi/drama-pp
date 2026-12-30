// Is a full write queue enough to hurt other cores, or does it matter how many banks the writes use?
// Writers send random rows of 1 to 32 banks; a victim core reads L3 hits, DDR5 and another channel.
#include <array>
#include <memory>
#include "../common/victim.h"

int main() {
    Lab lab = make_lab(kProbeCpu);
    const double ghz = tsc_ghz();
    const Chas chas(lab);
    const Victim victim(lab, ghz);
    FILE* f = open_csv("banks.csv");
    fprintf(f, "load,writers,offered_gbps,banks,write_gbps,wpq,wpq_55,tor,ingress");
    for (const auto& t : victim.targets) fprintf(f, ",\"%s\"", t.name.c_str());
    fprintf(f, "\n");
    printf("\n%-8s %7s %7s %5s | %6s %5s %6s %6s %7s | victim, reads/us:", "load", "writers", "offered", "banks", "GB/s", "WPQ", ">=55", "TOR", "ingress");
    for (const auto& t : victim.targets) printf(" %s;", t.name.c_str());
    printf("\n");
    struct Case { const char* name; int writers; double offered; };     // 0: as fast as possible
    for (const Case& c : std::vector<Case>{{"idle", 0, 0}, {"flood", 1, 0}, {"flood", 4, 0}, {"flood", 8, 0}, {"paced", 1, 2.0}})
        for (int banks : {1, 2, 4, 8, 16, 32}) {
            if (!c.writers && banks > 1) continue;
            const Lines all = random_lines(lab, banks);
            std::vector<std::unique_ptr<Writer>> w;
            for (int i = 0; i < c.writers; ++i) {
                w.emplace_back(new Writer);
                w.back()->start(kLoadCpus[i], every(all, i, c.writers), c.offered > 0 ? gap_for(c.offered, ghz) : 0);
            }
            usleep(10000);
            const Queues q = queues(lab, chas);
            const std::vector<double> m = rates({{lab.unit, kOccupancy[lab.pch] | at_least(55)}, {lab.unit, kHclk}}, 10);
            const std::vector<double> v = victim.rates_of_all();
            printf("%-8s %7d %7.1f %5d | %6.2f %5.1f %5.1f%% %6.1f %7.1f |", c.name, c.writers, c.offered, c.writers ? banks : 0, q.gbps, q.wpq, 100 * m[0] / m[1], q.tor, q.ingress);
            fprintf(f, "%s,%d,%.1f,%d,%.3f,%.2f,%.4f,%.2f,%.2f", c.name, c.writers, c.offered, c.writers ? banks : 0, q.gbps, q.wpq, m[0] / m[1], q.tor, q.ingress);
            for (double x : v) { printf(" %7.1f", x); fprintf(f, ",%.2f", x); }
            printf("\n");
            fprintf(f, "\n");
        }
    fclose(f);
}
