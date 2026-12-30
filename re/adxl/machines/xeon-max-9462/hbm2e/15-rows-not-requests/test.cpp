// Does the harm follow the number of writes to a bank, or the number of rows that it must open?
// One writer sends 1 to 16 lines of a row before the next row, at several rates, all in one bank.
#include "../common/victim.h"

int main() {
    Lab lab = make_lab(kProbeCpu);
    const double ghz = tsc_ghz();
    const Chas chas(lab);
    const Victim victim(lab, ghz);
    FILE* f = open_csv("rows.csv");
    fprintf(f, "lines_per_row,offered_gbps,write_gbps,rows_per_us,lines_per_activation,wpq,tor,ingress,l3_hits,other_memory\n");
    printf("\nvictim, idle: L3 hits %.1f reads/us, %s %.1f\n", victim.rate(victim.targets[0]), kOtherMemory, victim.rate(victim.targets[1]));
    printf("%9s %7s | %6s %8s %9s | %5s %6s %7s | %8s %s\n", "lines/row", "offered", "GB/s", "rows/us", "lines/ACT", "WPQ", "TOR", "ingress", "L3 hits", kOtherMemory);
    for (int per_row : {1, 2, 4, 8, 16}) {
        Lines l;
        std::mt19937_64 rng(5);
        std::vector<std::pair<size_t, int>> visits;                 // (row, first column)
        for (size_t r = 0; r < lab.rows.size(); ++r) for (int c = 0; c < 16; c += per_row) visits.push_back({r, c});
        std::shuffle(visits.begin(), visits.end(), rng);
        for (const auto& v : visits) for (int k = 0; k < per_row; ++k) l.push_back(lab.at(v.first, 0, v.second + k));
        for (double offered : {.5, .8, 1., 1.2, 1.5, 2., 3., 4., 6., 0.}) {         // 0: as fast as possible
            Writer w;
            w.start(kLoadCpus[0], l, offered > 0 ? gap_for(offered, ghz) : 0);
            usleep(10000);
            const Queues q = queues(lab, chas);
            const double hits = victim.rate(victim.targets[0]), other = victim.rate(victim.targets[1]);
            const double act = q.gbps / 64e-3 / q.rows_per_us;
            printf("%9d %7.1f | %6.2f %8.2f %9.2f | %5.1f %6.1f %7.1f | %8.1f %.1f\n", per_row, offered, q.gbps, q.rows_per_us, act, q.wpq, q.tor, q.ingress, hits, other);
            fprintf(f, "%d,%.1f,%.3f,%.3f,%.3f,%.2f,%.2f,%.2f,%.2f,%.2f\n", per_row, offered, q.gbps, q.rows_per_us, act, q.wpq, q.tor, q.ingress, hits, other);
        }
    }
    fclose(f);
}
