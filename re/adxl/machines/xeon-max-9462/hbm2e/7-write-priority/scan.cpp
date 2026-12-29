// Which event codes of the HBM2e controller react to the way writes are drained?
// usage: scan [0|1] [OUT.csv]    pseudo-channel that gets the load, as counted by the hardware
// Counts all event codes 0x00-0xfe (0xff is reserved by the kernel) with each single umask bit (and none) under six loads.
#include "../common/lab.h"

int main(int argc, char** argv) {
    const int want = argc > 1 ? atoi(argv[1]) : 0;
    Lab lab = make_lab(kProbeCpu);
    const size_t extra = lab.pch == want ? 0 : kOtherPch;
    const size_t parts = kReaderCpus.size() + 2;
    const int all = int(kReaderCpus.size());
    Load load;
    load.threads.emplace_back(writer, std::ref(load), kWriterCpu[0], lab.lines(0, parts, extra));
    for (int i = 0; i < all; ++i) load.threads.emplace_back(reader, std::ref(load), i, kReaderCpus[i], lab.lines(i + 1, parts, extra));
    struct Case { const char* name; int readers, gap; };
    const std::vector<Case> cases = {{"idle", 0, -1}, {"reads", all, -1}, {"writes", 0, 250}, {"isolated", all, 15000}, {"timed", all, 250}, {"level", all, 85}};
    std::vector<u64> configs;
    for (u64 e = 0; e < 255; ++e) { configs.push_back(e); for (int b = 0; b < 8; ++b) configs.push_back(e | 256UL << b); }
    std::vector<std::vector<double>> r(cases.size());
    for (size_t c = 0; c < cases.size(); ++c) {
        load.readers = cases[c].readers;
        load.gap = cases[c].gap;
        usleep(5000);
        for (size_t i = 0; i < configs.size(); i += 3) {
            std::vector<std::pair<Unit, u64>> e;
            for (size_t k = i; k < i + 3; ++k) e.push_back({lab.unit, configs[k]});
            for (double x : rates(e, 4)) r[c].push_back(x);
        }
    }
    FILE* f = open_csv(argc > 2 ? argv[2] : "scan.csv");
    fprintf(f, "event,umask,idle,reads,writes,isolated,timed,level\n");
    for (size_t i = 0; i < configs.size(); ++i) {
        double top = 0;
        for (auto& v : r) top = std::max(top, v[i]);
        if (top == 0) continue;
        fprintf(f, "0x%02x,0x%02x", int(configs[i] & 255), int(configs[i] >> 8));
        for (auto& v : r) fprintf(f, ",%.0f", v[i]);
        fprintf(f, "\n");
    }
    fclose(f);
}
