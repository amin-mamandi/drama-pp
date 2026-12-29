// Check the meaning of event codes that are not in Intel's list.
#include "../common/lab.h"

static double mega(const Unit& u, u64 config, int ms = 10) { return rates({{u, config}}, ms)[0] * 1e-6; }

// Counter configurations of events first..last (all umask values) that see traffic.
static std::vector<u64> active(const Unit& u, int first, int last) {
    std::vector<u64> all, hit;
    for (int e = first; e <= last; ++e) for (int m = 0; m < 256; ++m) all.push_back(u64(e) | u64(m) << 8);
    for (size_t i = 0; i < all.size(); i += 4) {
        std::vector<std::pair<Unit, u64>> ev;
        for (size_t k = i; k < i + 4; ++k) ev.push_back({u, all[k]});
        const std::vector<double> r = rates(ev, 2);
        for (size_t k = 0; k < 4; ++k) if (r[k] > 1e5) hit.push_back(all[i + k]);
    }
    return hit;
}

int main() {
    Lab lab = make_lab(kProbeCpu);
    if (lab.pch) die("this test needs pseudo-channel 0; run it again");
    const Unit& u = lab.unit;

    // Part 1: per-bank commands. Load one bank at a time and see which code reacts.
    FILE* f = open_csv("per-bank.csv");
    fprintf(f, "kind,bank_mask,event,umask,share_of_commands\n");
    for (int writes : {0, 1}) {
        std::vector<u64> codes;
        const int first = writes ? 0xb8 : 0xb0;
        {
            Load load;
            if (writes) load.threads.emplace_back(writer, std::ref(load), kWriterCpu[0], lab.lines(0, 2));
            else for (int i = 0; i < 4; ++i) load.threads.emplace_back(reader, std::ref(load), i, kReaderCpus[i], lab.lines(i, 4));
            load.readers = 4;
            load.gap = writes ? 100 : -1;
            usleep(3000);
            codes = active(u, first, first + 7);
        }
        printf("%s: %zu codes react when all 32 banks are used\n", writes ? "writes" : "reads", codes.size());
        for (size_t b = 0; b < 32; ++b) {
            Load load;
            Lines l;
            for (size_t r = 0; r < lab.rows.size(); ++r) l.push_back(lab.at(r, b));
            if (writes) load.threads.emplace_back(writer, std::ref(load), kWriterCpu[0], l);
            else load.threads.emplace_back(reader, std::ref(load), 0, kReaderCpus[1], l);
            load.readers = 1;
            load.gap = writes ? 250 : -1;
            usleep(2000);
            const double all = mega(u, writes ? 0xf005 : 0xcf05, 5);
            printf("bank %2zu, bits 0x%05zx:", size_t(b), bank_mask(b));
            for (size_t i = 0; i < codes.size(); i += 4) {
                std::vector<std::pair<Unit, u64>> ev;
                for (size_t k = i; k < std::min(i + 4, codes.size()); ++k) ev.push_back({u, codes[k]});
                const std::vector<double> r = rates(ev, 3);
                for (size_t k = 0; k < r.size(); ++k) {
                    const double share = r[k] * 1e-6 / all;
                    if (share < 0.5) continue;
                    const int e = codes[i + k] & 255, m = int(codes[i + k] >> 8);
                    printf(" %02x/%02x %.2f", e, m, share);
                    fprintf(f, "%s,0x%05zx,0x%02x,0x%02x,%.3f\n", writes ? "write" : "read", bank_mask(b), e, m, share);
                }
            }
            printf("\n");
        }
    }
    fclose(f);

    // The same search on the other pseudo-channel, for reads.
    f = open_csv("per-bank-pch1.csv");
    fprintf(f, "kind,bank_mask,event,umask,share_of_commands\n");
    std::vector<u64> codes;
    for (int b = -1; b < 32; ++b) {                     // -1: all banks, to find the active codes
        Load load;
        Lines l;
        for (size_t r = 0; r < lab.rows.size(); ++r)
            for (int k = 0; k < 32; ++k) if (b < 0 || k == b) l.push_back(flip(lab.at(r, k), kOtherPch));
        std::mt19937_64 rng(9);
        std::shuffle(l.begin(), l.end(), rng);
        load.threads.emplace_back(reader, std::ref(load), 0, kReaderCpus[1], l);
        load.readers = 1;
        usleep(2000);
        if (b < 0) { codes = active(u, 0xb0, 0xb7); printf("other pseudo-channel, reads: %zu codes react\n", codes.size()); continue; }
        const double all = mega(u, 0xcf05, 5);
        printf("bank %2zu, bits 0x%05zx:", size_t(b), bank_mask(b));
        for (size_t i = 0; i < codes.size(); i += 4) {
            std::vector<std::pair<Unit, u64>> ev;
            for (size_t k = i; k < std::min(i + 4, codes.size()); ++k) ev.push_back({u, codes[k]});
            const std::vector<double> r = rates(ev, 3);
            for (size_t k = 0; k < r.size(); ++k) {
                const double share = r[k] * 1e-6 / all;
                if (share < 0.5) continue;
                printf(" %02x/%02x %.2f", int(codes[i + k] & 255), int(codes[i + k] >> 8), share);
                fprintf(f, "read,0x%05zx,0x%02x,0x%02x,%.3f\n", bank_mask(b), int(codes[i + k] & 255), int(codes[i + k] >> 8), share);
            }
        }
        printf("\n");
    }
    fclose(f);

    // Parts 2 and 3: queue levels and commands by mode, under mixed loads.
    const size_t parts = kReaderCpus.size() + 2;
    Load load;
    load.threads.emplace_back(writer, std::ref(load), kWriterCpu[0], lab.lines(0, parts));
    for (size_t i = 0; i < kReaderCpus.size(); ++i)
        load.threads.emplace_back(reader, std::ref(load), int(i), kReaderCpus[i], lab.lines(i + 1, parts));
    load.readers = int(kReaderCpus.size());
    f = open_csv("levels.csv");
    fprintf(f, "gap_cycles,queue,umask,level,hidden_counter,threshold_counter\n");
    for (int gap : {250, 160, 85}) {
        load.gap = gap;
        usleep(3000);
        printf("\none write per %d cycles\n  queue levels, Mcycles/s: hidden counter / documented occupancy counter with threshold\n", gap);
        for (int q = 0; q < 2; ++q) {
            printf("  %s:", q ? "WPQ" : "RPQ");
            for (int bit = 0; bit < 7; ++bit) {
                const double h = mega(u, (q ? 0x22 : 0x12) | 256UL << bit), t = mega(u, (q ? 0x82 : 0x80) | at_least(1 << bit));
                printf("  >=%d: %.0f / %.0f", 1 << bit, h, t);
                fprintf(f, "%d,%s,0x%02x,%d,%.2f,%.2f\n", gap, q ? "WPQ" : "RPQ", 1 << bit, 1 << bit, h, t);
            }
            printf("\n");
        }
        const double rn = mega(u, 0x0104, 20), rd = mega(u, 0x0204, 20), wn = mega(u, 0x0404, 20), wd = mega(u, 0x0804, 20);
        printf("  commands, M/s: event 04: %.2f %.2f %.2f %.2f; 1+2 = %.2f, all reads %.2f; 4+8 = %.2f, all writes %.2f; 2+8 = %.2f, drain modes (07/4 + 07/8) %.2f\n",
               rn, rd, wn, wd, rn + rd, mega(u, 0xcf05, 20), wn + wd, mega(u, 0xf005, 20), rd + wd, mega(u, 0x0407, 20) + mega(u, 0x0807, 20));
        printf("  activations, M/s: 02/1 %.2f, reads %.2f; 02/2 %.2f, writes %.2f; both %.2f, all activations %.2f\n", mega(u, 0x0102, 20), mega(u, 0x0110, 20),
               mega(u, 0x0202, 20), mega(u, 0x0120, 20), mega(u, 0x0302, 20), mega(u, 0xff02, 20));
        printf("  drains, M/s: started 50/1 %.3f 50/2 %.3f, 51/1 %.3f 51/2 %.3f; forced cycles 52/2 %.1f\n", mega(u, 0x0150, 20), mega(u, 0x0250, 20), mega(u, 0x0151, 20), mega(u, 0x0251, 20), mega(u, 0x0252, 20));
    }
    fclose(f);
}
