// Which phase of a test causes underfill reads? Counts all HBM2e units (DDR5: all
// DDR5 units) during each phase, in million lines.
#include "../../hbm2e/common/lab.h"
#include <functional>

int main() {
    std::vector<int> imc;
    const std::vector<Unit> chas = find_units("uncore_cha");
    for (const Unit& u : find_units(kUnits)) for (u64 e : {0xc305, 0xcc05, 0xf005}) imc.push_back(open_counter(u, e));
    const size_t dram = imc.size();
    std::vector<int> cha;
    for (const Unit& u : chas) cha.push_back(open_counter(u, 0x0a5b));
    auto sum = [&](size_t which) {
        double s = 0;
        u64 v[3];
        if (which < 3) { for (size_t i = which; i < dram; i += 3) { if (read(imc[i], v, 24) != 24) die("read"); s += v[0]; } return s / kLineCommands; }
        for (int f : cha) { if (read(f, v, 24) != 24) die("read"); s += v[0]; }
        return s;
    };
    FILE* csv = open_csv("phases.csv");
    fprintf(csv, "phase,normal_reads_M,underfill_reads_M,writes_M,partial_writes_M\n");
    printf("%-34s %12s %12s %12s %12s   (million lines)\n", "phase", "reads", "underfill", "writes", "partial wr");
    auto run = [&](const char* name, const std::function<void()>& f) {
        double a[4], b[4];
        for (size_t i = 0; i < 4; ++i) a[i] = sum(i);
        f();
        for (size_t i = 0; i < 4; ++i) b[i] = sum(i);
        printf("%-34s", name);
        fprintf(csv, "%s", name);
        for (size_t i = 0; i < 4; ++i) { printf(" %12.3f", (b[i] - a[i]) * 1e-6); fprintf(csv, ",%.4f", (b[i] - a[i]) * 1e-6); }
        printf("\n");
        fprintf(csv, "\n");
    };
    pin(kProbeCpu);
    char* mem = nullptr;
    run("allocate (kernel clears pages)", [&] { mem = allocate(kBytes); });
    run("wait 0.5 s", [] { usleep(500000); });
    Lines rows;
    run("find rows (reads, clflush)", [&] { rows = find_bank_rows(mem, kBytes, kFlips, 512); });
    Lines l;
    for (size_t r = 0; r < rows.size(); ++r) for (size_t b = 0; b < 16; ++b) l.push_back(flip(rows[r], bank_mask(b)));
    std::mt19937_64 rng(1);
    std::shuffle(l.begin(), l.end(), rng);
    const size_t half = l.size() / 2;
    const Lines w(l.begin(), l.begin() + half), r(l.begin() + half, l.end());
    run("AVX-512 writer, one write per 85", [&] { Load x; x.gap = 85; x.threads.emplace_back(writer, std::ref(x), 1, w); usleep(300000); });
    run("12 readers", [&] { Load x; x.readers = 12; for (int i = 0; i < 12; ++i) x.threads.emplace_back(reader, std::ref(x), i, kReaderCpus[i], r); usleep(300000); });
    run("probe reads", [&] { (void)probe(r, 1000000); });
    run("12 readers and the writer", [&] { Load x; x.readers = 12; x.gap = 85; x.threads.emplace_back(writer, std::ref(x), 1, w); for (int i = 0; i < 12; ++i) x.threads.emplace_back(reader, std::ref(x), i, kReaderCpus[i], r); usleep(300000); });
    run("free the memory", [&] { munmap(mem, kBytes); usleep(100000); });
    fclose(csv);
}
