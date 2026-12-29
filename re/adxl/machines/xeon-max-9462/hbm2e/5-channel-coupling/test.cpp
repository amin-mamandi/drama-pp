// Do the two pseudo-channels of a channel drain their write queues together?
//
// Pseudo-channel B gets busy reads and slow writes, so it drains on its timer.
// Pseudo-channel A gets no load, reads, or reads and fast writes. If the drains are
// coupled, B's queue empties more often when A drains often.
// Control: the same load on another channel (C) instead of A.
#include "../common/lab.h"

int main() {
    Lab lab = make_lab(kProbeCpu);
    const size_t half = 6, parts = 2 * (half + 1);
    Load a, b, other;
    a.threads.emplace_back(writer, std::ref(a), kWriterCpu[0], lab.lines(0, parts));
    b.threads.emplace_back(writer, std::ref(b), kWriterCpu[1], lab.lines(1, parts, kOtherPch));
    other.threads.emplace_back(writer, std::ref(other), kWriterCpu[0], lab.lines(0, parts, kOtherChannel));
    for (size_t i = 0; i < half; ++i) {
        other.threads.emplace_back(reader, std::ref(other), int(i), kReaderCpus[2 * i], lab.lines(2 + 2 * i, parts, kOtherChannel));
        a.threads.emplace_back(reader, std::ref(a), int(i), kReaderCpus[2 * i], lab.lines(2 + 2 * i, parts));
        b.threads.emplace_back(reader, std::ref(b), int(i), kReaderCpus[2 * i + 1], lab.lines(3 + 2 * i, parts, kOtherPch));
    }
    struct Case { const char* name; int readers, gap; bool control; };
    const std::vector<Case> cases = {{"none", 0, -1, false}, {"reads", 6, -1, false}, {"reads+slow_writes", 6, 400, false},
        {"reads+fast_writes", 6, 85, false}, {"C:reads+fast_writes", 6, 85, true}};
    FILE* f = open_csv("levels.csv");
    fprintf(f, "load_on_a,b_gap_cycles,pch,read_gbps,write_gbps,reads_pending,level,share_of_cycles,rises_per_us\n");
    printf("%-20s %5s | %6s %6s %7s %7s | %6s %6s %7s %7s %9s\n", "load on A", "B gap", "A rd", "A wr", "A RPQ>0", "A WPQ", "B rd", "B wr", "B RPQ>0", "B WPQ", "B period us (rises through level 4)");
    b.readers = int(half);
    for (int gap : {400, 250})
        for (const Case& c : cases) {
            a.readers = c.control ? 0 : c.readers;
            a.gap = c.control ? -1 : c.gap;
            other.readers = c.control ? c.readers : 0;
            other.gap = c.control ? c.gap : -1;
            b.gap = gap;
            usleep(5000);
            double out[2][5];
            const double hclk = rates({{lab.unit, kHclk}}, 20)[0];
            for (int side = 0; side < 2; ++side) {
                const int p = side ? 1 - lab.pch : lab.pch;
                const std::vector<double> s = rates({{lab.unit, kReadInserts[p]}, {lab.unit, kInserts[p]}, {lab.unit, kReadOccupancy[p] | at_least(1)}, {lab.unit, kOccupancy[p]}}, 40);
                out[side][0] = s[0] * 64e-9; out[side][1] = s[1] * 64e-9; out[side][2] = s[2] / hclk; out[side][3] = s[3] / hclk; out[side][4] = 0;
                for (int n = 1; n <= 66; ++n) {
                    const std::vector<double> v = rates({{lab.unit, kOccupancy[p] | at_least(n)}, {lab.unit, kOccupancy[p] | at_least(n) | kEdge}}, 5);
                    fprintf(f, "%s,%d,%s,%.3f,%.3f,%.4f,%d,%.6f,%.4f\n", c.name, gap, side ? "B" : "A", out[side][0], out[side][1], out[side][2], n, v[0] / hclk, v[1] * 1e-6);
                    if (n == 4) out[side][4] = v[1] ? 1e6 / v[1] : 0;
                }
            }
            printf("%-20s %5d | %6.2f %6.2f %6.1f%% %7.1f | %6.2f %6.2f %6.1f%% %7.1f %9.2f\n", c.name, gap, out[0][0], out[0][1], 100 * out[0][2], out[0][3],
                   out[1][0], out[1][1], 100 * out[1][2], out[1][3], out[1][4]);
        }
    fclose(f);
}
