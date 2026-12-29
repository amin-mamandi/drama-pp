// Does the page policy adapt to the access pattern?
//
// Reads go to one bank at a fixed interval, one at a time. Each row gets K reads in
// a row before the next row. If the controller always closes a row after the same
// idle time, activations per read do not depend on K at long intervals. If it learns
// that reads return to the same row, it keeps rows open and activations fall.
#include "../common/lab.h"

int main() {
    Lab lab = make_lab(kProbeCpu);
    if (lab.pch) die("this test needs pseudo-channel 0; run it again");
    const double ghz = tsc_ghz();
    const int count = 20000;
    const std::vector<u64> events = {kReadInserts[0], kActAll, kPreRead[0], kPreIdle[0]};
    FILE* f = open_csv("adapt.csv");
    fprintf(f, "interval_ns,reads_per_visit,activations_per_read,precharge_conflict_per_read,precharge_idle_per_read,median_ns_first,median_ns_later\n");
    printf("every ns, reads per visit | activations, conflict precharges, idle precharges per read | median ns of the first, later reads\n");
    std::mt19937_64 rng(3);
    for (int interval : {100, 200, 400, 1000})
        for (int visit : {1, 2, 4, 8, 16, 64}) {
            std::vector<int> fd;
            for (u64 e : events) fd.push_back(open_counter(lab.unit, e));
            u64 a[4][3], b[4][3];
            std::vector<double> ns[2];
            for (size_t i = 0; i < 4; ++i) if (read(fd[i], a[i], 24) != 24) die("counter read failed");
            u64 next = __rdtsc();
            size_t row = 0;
            for (int i = 0; i < count; ++i) {
                if (i % visit == 0) row = (row + 1 + rng() % 511) % 512;    // always another row
                char* p = lab.at(row, 0, i % 16);
                _mm_clflush(p);                                             // also loads the address translation
                _mm_mfence();
                while (__rdtsc() < next) {}
                next = __rdtsc() + u64(interval * ghz);
                ns[i % visit > 0].push_back(timed_load(p) / ghz);
                _mm_clflush(p);
            }
            for (size_t i = 0; i < 4; ++i) { if (read(fd[i], b[i], 24) != 24) die("counter read failed"); close(fd[i]); }
            auto delta = [&](int i) { return double(b[i][0] - a[i][0]); };
            double med[2] = {0, 0};
            for (int k = 0; k < 2; ++k) if (!ns[k].empty()) { std::sort(ns[k].begin(), ns[k].end()); med[k] = quantile(ns[k], .5); }
            printf("%5d %3d | %.2f %.2f %.2f | %.0f %.0f\n", interval, visit, delta(1) / delta(0), delta(2) / delta(0), delta(3) / delta(0), med[0], med[1]);
            fprintf(f, "%d,%d,%.3f,%.3f,%.3f,%.1f,%.1f\n", interval, visit, delta(1) / delta(0), delta(2) / delta(0), delta(3) / delta(0), med[0], med[1]);
        }
    fclose(f);
}
