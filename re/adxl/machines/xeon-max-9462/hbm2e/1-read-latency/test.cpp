// How much do writes, and the drains they cause, delay reads?
#include "../common/lab.h"

int main() {
    Lab lab = make_lab(kProbeCpu);
    const double ghz = tsc_ghz();
    const size_t parts = kReaderCpus.size() + 2;
    Load load;
    load.threads.emplace_back(writer, std::ref(load), kWriterCpu[0], lab.lines(0, parts));
    for (size_t i = 0; i < kReaderCpus.size(); ++i)
        load.threads.emplace_back(reader, std::ref(load), int(i), kReaderCpus[i], lab.lines(i + 2, parts));

    struct Target { const char* name; size_t mask; };
    const std::vector<Target> targets = {{"same", 0}, {"other_pch", kOtherPch}, {"other_channel", kOtherChannel}};
    struct Case { const char* name; int readers, gap; };
    const int all = int(kReaderCpus.size());
    const std::vector<Case> cases = {{"idle", 0, -1}, {"reads", all, -1}, {"reads+writes", all, 800}, {"reads+writes", all, 400},
        {"reads+writes", all, 250}, {"reads+writes", all, 180}, {"reads+writes", all, 160}, {"reads+writes", all, 120}, {"reads+writes", all, 85}};
    FILE* sum = open_csv("summary.csv");
    FILE* cdf = open_csv("distribution.csv");
    FILE* tr = open_csv("trace.csv");
    fprintf(sum, "load,gap_cycles,target,read_gbps,write_gbps,mean_ns,p50_ns,p90_ns,p99_ns,p99_9_ns\n");
    fprintf(cdf, "load,gap_cycles,target,quantile,ns\n");
    fprintf(tr, "load,gap_cycles,time_us,ns\n");
    printf("%-13s %5s %-14s %6s %6s | %6s %6s %6s %6s %6s (ns)\n", "load", "gap", "probe target", "rd", "wr", "mean", "p50", "p90", "p99", "p99.9");
    for (const Case& c : cases)
        for (const Target& t : targets) {
            load.readers = c.readers;
            load.gap = c.gap;
            usleep(5000);
            const std::vector<Sample> s = probe(lab.lines(1, parts, t.mask), 300000);
            const std::vector<double> r = rates({{lab.unit, kReadInserts[lab.pch]}, {lab.unit, kInserts[lab.pch]}}, 20);
            std::vector<double> ns;
            double mean = 0;
            for (const Sample& x : s) if (x.cycles < 30000 * ghz) { ns.push_back(x.cycles / ghz); mean += ns.back(); }  // longer: preempted
            mean /= ns.size();
            std::sort(ns.begin(), ns.end());
            const double q[4] = {quantile(ns, .5), quantile(ns, .9), quantile(ns, .99), quantile(ns, .999)};
            printf("%-13s %5d %-14s %6.2f %6.2f | %6.0f %6.0f %6.0f %6.0f %6.0f\n", c.name, c.gap, t.name, r[0] * 64e-9, r[1] * 64e-9, mean, q[0], q[1], q[2], q[3]);
            fprintf(sum, "%s,%d,%s,%.3f,%.3f,%.1f,%.1f,%.1f,%.1f,%.1f\n", c.name, c.gap, t.name, r[0] * 64e-9, r[1] * 64e-9, mean, q[0], q[1], q[2], q[3]);
            for (double p : {0., .01, .05, .1, .2, .3, .4, .5, .6, .7, .8, .85, .9, .93, .95, .97, .98, .99, .993, .995, .997, .998, .999, .9995, .9999})
                fprintf(cdf, "%s,%d,%s,%.4f,%.1f\n", c.name, c.gap, t.name, p, quantile(ns, p));
            if (!t.mask) for (size_t i = 100000; i < 110000; ++i)
                fprintf(tr, "%s,%d,%.3f,%.0f\n", c.name, c.gap, (s[i].when - s[100000].when) / ghz / 1e3, s[i].cycles / ghz);
        }
    for (FILE* f : {sum, cdf, tr}) fclose(f);
}
