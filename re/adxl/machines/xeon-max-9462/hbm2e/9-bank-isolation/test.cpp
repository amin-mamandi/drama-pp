// Which banks lose read bandwidth when another program writes, and why?
// Uses the per-bank command counters and the read/write split by drain mode.
#include "../common/lab.h"

// Per-bank command counter of pseudo-channel 0: event b0 (reads) or b8 (writes),
// plus 2 for the second stack ID; umask 0x40 | bank group << 2 | bank.
#ifdef DDR5
static u64 bank_code(const Lab& lab, size_t bank, bool write) {
    static std::vector<u64> known(32);              // looked up once, before any load
    if (!known[bank]) known[bank] = bank_counter(lab.unit, lab.pch, {lab.at(0, bank), lab.at(1, bank)});
    if (!known[bank]) die("no per-bank counter reacts");
    return known[bank] + (write ? 8 : 0);
}
#else
static u64 bank_code(const Lab& lab, size_t bank, bool write) {
    char* line = lab.at(0, bank);
    const size_t m = uintptr_t(line) & (kPage - 1);
    return ((write ? 0xb8 : 0xb0) | (m >> 18 & 1) << 1) |
           (0x40 | (m >> 14 & 1) << 3 | (m >> 12 & 1) << 2 | (m >> 17 & 1) << 1 | (m >> 15 & 1)) << 8;
}
#endif

// Commands by type and drain mode, all in million per second.
struct Modes { double read, read_drain, write, write_drain, cycles, by_age, by_level; };
static Modes modes(const Unit& u) {
    const std::vector<double> a = rates({{u, 0x0104}, {u, 0x0204}, {u, 0x0404}, {u, 0x0804}}, 25);
    const std::vector<double> b = rates({{u, 0x0252}, {u, 0x0150}, {u, 0x0250}}, 25);
    return {a[0] * 1e-6, a[1] * 1e-6, a[2] * 1e-6, a[3] * 1e-6, b[0] * 1e-6, b[1] * 1e-6, b[2] * 1e-6};
}

int main() {
    Lab lab = make_lab(kProbeCpu);
    if (lab.pch) die("this test needs pseudo-channel 0; run it again");
    const Unit& u = lab.unit;
    for (size_t b = 0; b < 8; ++b) (void)bank_code(lab, b, false);
    const double hclk = rates({{u, kHclk}}, 20)[0] * 1e-6, gb = kCommandBytes * 1e-3;

    // Part 1: eight readers, each in its own bank (0-7). One writer.
    FILE* f = open_csv("banks.csv");
    fprintf(f, "writer,gap_cycles,write_gbps,bank,read_gbps,writes_gbps_in_bank\n");
    printf("part 1: read GB/s of each bank\n%-22s %6s %6s | %s | drains/us by age, level; share of time in drains\n", "writer", "gap", "wr", "bank 0 (reader 0) ... bank 7");
    {
        const size_t readers = 8;
        Load r, same, spread, single;
        auto rows_of = [&](size_t bank, size_t first, size_t last) {
            Lines l;
            for (size_t i = first; i < last; ++i) l.push_back(lab.at(i, bank));
            return l;
        };
        for (size_t i = 0; i < readers; ++i)
            r.threads.emplace_back(reader, std::ref(r), int(i), kReaderCpus[i < 6 ? i : i + 2], rows_of(i, 0, 256));
        Lines all;
        for (size_t i = 256; i < 512; ++i) for (size_t b = readers; b < 32; ++b) all.push_back(lab.at(i, b));
        std::mt19937_64 rng(5);
        std::shuffle(all.begin(), all.end(), rng);
        same.threads.emplace_back(writer, std::ref(same), kWriterCpu[0], rows_of(0, 256, 512));
        spread.threads.emplace_back(writer, std::ref(spread), kWriterCpu[0], all);
        single.threads.emplace_back(writer, std::ref(single), kWriterCpu[0], rows_of(31, 256, 512));
        r.readers = int(readers);
        struct Case { const char* name; Load* load; };
        for (const Case& c : std::vector<Case>{{"none", nullptr}, {"banks 8-31", &spread}, {"bank 31", &single}, {"bank 0", &same}})
            for (int gap : {800, 400, 250, 180}) {
                if (!c.load && gap != 800) continue;
                same.gap = spread.gap = single.gap = -1;
                if (c.load) c.load->gap = gap;
                usleep(5000);
                const double wr = rates({{u, kInserts[0]}}, 20)[0] * 64e-9;
                printf("%-22s %6d %6.2f |", c.name, c.load ? gap : 0, wr);
                for (size_t b = 0; b < readers; ++b) {
                    const std::vector<double> x = rates({{u, bank_code(lab, b, false)}, {u, bank_code(lab, b, true)}}, 15);
                    printf(" %5.2f", x[0] * kCommandBytes * 1e-9);
                    fprintf(f, "%s,%d,%.3f,%zu,%.4f,%.4f\n", c.name, c.load ? gap : 0, wr, b, x[0] * kCommandBytes * 1e-9, x[1] * kCommandBytes * 1e-9);
                }
                const Modes m = modes(u);
                printf(" | %.2f %.2f %4.1f%%\n", m.by_age, m.by_level, 100 * m.cycles / hclk);
            }
    }
    fclose(f);

    // Part 2: reads and writes inside and outside of drains. Random banks.
    const size_t parts = kReaderCpus.size() + 2;
    Load load;
    load.threads.emplace_back(writer, std::ref(load), kWriterCpu[0], lab.lines(0, parts));
    for (size_t i = 0; i < kReaderCpus.size(); ++i)
        load.threads.emplace_back(reader, std::ref(load), int(i), kReaderCpus[i], lab.lines(i + 1, parts));
    load.readers = int(kReaderCpus.size());
    f = open_csv("drains.csv");
    fprintf(f, "gap_cycles,write_gbps,time_in_drains,read_gbps_outside,read_gbps_in_drain,write_gbps_outside,write_gbps_in_drain,drains_by_age_per_us,drains_by_level_per_us,share_of_writes_in_drains\n");
    printf("\npart 2: GB/s while the controller is outside / inside a drain\n%5s %6s %9s | %13s | %13s | %15s | %s\n", "gap", "wr", "in drains", "reads", "writes", "drains/us a, l", "writes sent in drains");
    for (int gap : {5000, 1200, 800, 400, 250, 200, 180, 170, 160, 140, 120, 100, 85, 70}) {
        load.gap = gap;
        usleep(5000);
        const Modes m = modes(u);
        const double t = m.cycles / hclk, wr = (m.write + m.write_drain) * gb, share = m.write_drain / (m.write + m.write_drain);
        const double v[4] = {m.read * gb / (1 - t), m.read_drain * gb / t, m.write * gb / (1 - t), m.write_drain * gb / t};
        printf("%5d %6.2f %8.1f%% | %5.2f / %5.2f | %5.2f / %5.2f | %6.2f %6.2f   | %.0f%%\n", gap, wr, 100 * t, v[0], v[1], v[2], v[3], m.by_age, m.by_level, 100 * share);
        fprintf(f, "%d,%.3f,%.4f,%.3f,%.3f,%.3f,%.3f,%.4f,%.4f,%.4f\n", gap, wr, t, v[0], v[1], v[2], v[3], m.by_age, m.by_level, share);
    }
    fclose(f);
}
