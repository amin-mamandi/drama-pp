// What happens to a read, or to a second write, of a line that still waits in the
// write pending queue (WPQ)?
//
// One thread works on bank 0: every 20 us it writes a line, waits, and then reads or
// writes again. Readers in the other banks keep the read queue busy, so that writes
// stay in the WPQ for up to 4 us. The per-bank counters see only the commands of bank 0.
#include "../common/lab.h"

enum Second { kNothing, kReadOnly, kReadSame, kReadOther, kWriteSame };
static const char* const kNames[] = {"write", "read", "write, read it", "write, read another line", "write, write it again"};
static const double kPeriodUs = 20;

struct Worker {
    std::atomic<bool> stop{false}, record{false};
    std::atomic<int> second{0}, delay{0};           // delay in cycles, from the write to the second access
    std::atomic<u64> loops{0};
    std::vector<double> cycles;
};

static void work(Worker& w, const Lines& lines, const Lines& others, double ghz) {
    pin(kWriterCpu[0]);
    for (char* p : lines) _mm_clflush(p);
    for (char* p : others) _mm_clflush(p);
    for (size_t i = 0; !w.stop; i = (i + 1) % lines.size()) {
        const int second = w.second;
        const u64 t0 = __rdtsc();
        if (second != kReadOnly) { write_line(lines[i]); _mm_sfence(); }
        while (__rdtsc() < t0 + w.delay) _mm_pause();
        if (second == kWriteSame) { write_line(lines[i]); _mm_sfence(); }
        if (second == kReadOnly || second == kReadSame || second == kReadOther) {
            char* p = second == kReadSame ? lines[i] : others[i];
            const unsigned c = timed_load(p);
            _mm_clflush(p);
            if (w.record && w.cycles.size() < w.cycles.capacity()) w.cycles.push_back(c);
        }
        ++w.loops;
        while (__rdtsc() < t0 + u64(kPeriodUs * 1e3 * ghz)) _mm_pause();
    }
}

int main() {
    Lab lab = make_lab(kProbeCpu);
    const double ghz = tsc_ghz();
    Lines lines, others;                                // all in bank 0, one line per row
    for (size_t r = 0; r < 256; ++r) { lines.push_back(lab.at(r, 0)); others.push_back(lab.at(r + 256, 0)); }
    const u64 reads = bank_counter(lab.unit, lab.pch, lines), writes = reads + 8;
    const u64 pch = u64(1 + lab.pch) << 8;              // WPQ_READ_HIT and WPQ_WRITE_HIT need a umask: 1 for PCH0, 2 for PCH1. Umask 0 never counts
    if (!reads) die("no per-bank counter reacts");
    printf("per-bank counters: reads 0x%02x, writes 0x%02x, umask 0x%02x\n", int(reads & 255), int(writes & 255), int(reads >> 8));

    FILE* f = open_csv("hits.csv");
    fprintf(f, "readers,case,delay_us,read_commands,write_commands,wpq_read_hit,wpq_write_hit,wpq_inserts,wpq_occupancy,p50_ns,p90_ns\n");
    Worker w;
    std::thread t(work, std::ref(w), std::cref(lines), std::cref(others), ghz);
    for (int n : {0, 4, 11}) {
        Load load;
        load.readers = n;
        for (int i = 0; i < n; ++i) {
            Lines l;                                    // banks 1-31
            for (size_t r = i; r < lab.rows.size(); r += n) for (int b = 1; b < 32; ++b) l.push_back(lab.at(r, b));
            std::mt19937_64 rng(i);
            std::shuffle(l.begin(), l.end(), rng);
            load.threads.emplace_back(reader, std::ref(load), i, kReaderCpus[i], l);
        }
        usleep(5000);
        printf("\n%d readers in other banks; commands to bank 0 per round (one line = %d)\n%-26s %6s | %5s %6s | %8s %9s | %7s %7s | %s\n", n, kLineCommands, "case", "delay", "reads", "writes", "read hit", "write hit", "inserts", "entries", "read latency p50, p90 (ns)");
        for (int second : {kNothing, kReadOnly, kReadSame, kReadOther, kWriteSame})
            for (double us : {.2, .5, 1., 1.5, 2., 2.5, 3., 3.5, 4., 5., 10.}) {
                if (second <= kReadOnly && us > .2) continue;
                w.second = second;
                w.delay = int(us * 1e3 * ghz);
                usleep(1000);
                w.cycles.clear();
                w.cycles.reserve(100000);
                w.record = true;
                const double k = kPeriodUs * 1e-6;      // events/s -> events per round
                const std::vector<double> r = rates({{lab.unit, reads}, {lab.unit, writes}, {lab.unit, 0x23 | pch}, {lab.unit, 0x24 | pch}}, 60);
                w.record = false;
                usleep(100);
                std::vector<double> ns;
                for (double c : w.cycles) ns.push_back(c / ghz);
                std::sort(ns.begin(), ns.end());
                const std::vector<double> q = rates({{lab.unit, kInserts[lab.pch]}, {lab.unit, kOccupancy[lab.pch]}, {lab.unit, kHclk}}, 40);
                const double p50 = ns.empty() ? 0 : quantile(ns, .5), p90 = ns.empty() ? 0 : quantile(ns, .9);
                printf("%-26s %6.1f | %5.2f %6.2f | %8.2f %9.2f | %7.2f %7.3f | %.0f %.0f\n", kNames[second], us, r[0] * k, r[1] * k, r[2] * k, r[3] * k, q[0] * k, q[1] / q[2], p50, p90);
                fprintf(f, "%d,\"%s\",%.1f,%.3f,%.3f,%.3f,%.3f,%.3f,%.4f,%.1f,%.1f\n", n, kNames[second], us, r[0] * k, r[1] * k, r[2] * k, r[3] * k, q[0] * k, q[1] / q[2], p50, p90);
            }
    }
    w.stop = true;
    t.join();
    fclose(f);
}
