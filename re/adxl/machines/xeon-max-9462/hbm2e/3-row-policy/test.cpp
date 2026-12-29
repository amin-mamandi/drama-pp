// How long does the controller keep a row open after a read?
//
// Start a read of line A (a prefetch, so the CPU does not wait for the data). After
// a set delay, time a read of line B:
//   same_row:  B is in the row that A opened. Fast while the row is open.
//   other_row: B is in another row of the same bank. Slow while A's row is open.
//   other_bank: control; A does not touch B's bank.
#include "../common/lab.h"

int main() {
    Lab lab = make_lab(kProbeCpu);
    const double ghz = tsc_ghz();
    Load load;                                          // reads to the other 31 banks
    for (size_t i = 0; i < 6; ++i) {
        Lines l;
        for (size_t r = i; r < 256; r += 6) for (size_t b = 1; b < 32; ++b) l.push_back(lab.at(r, b));
        std::mt19937_64 rng(i);
        std::shuffle(l.begin(), l.end(), rng);
        load.threads.emplace_back(reader, std::ref(load), int(i), kReaderCpus[i], l);
    }
    FILE* f = open_csv("latency.csv");
    fprintf(f, "background_readers,delay_ns,pair,median_ns,p10_ns,p90_ns,idle_precharges_per_read_pair\n");
    printf("%7s %8s | %9s %9s %10s (median ns) | precharges by the idle timer, per same_row pair\n", "readers", "delay ns", "same_row", "other_row", "other_bank");
    std::mt19937_64 rng(3);
    for (int readers : {0, 1, 6}) {
        load.readers = readers;
        for (int wait : {0, 10, 20, 30, 40, 50, 60, 70, 80, 90, 100, 120, 140, 160, 200, 300, 500, 1000, 2000, 5000, 8000, 10000, 12000, 20000}) {
            double med[3], pre = 0;
            const int count = 1500;
            for (int kind = 0; kind < 3; ++kind) {
                std::vector<double> ns;
                const int fd = open_counter(lab.unit, kPreIdle[lab.pch]);
                u64 a[3], b[3];
                if (read(fd, a, 24) != 24) die("counter read failed");
                for (int i = 0; i < count; ++i) {
                    const size_t r = 256 + rng() % 256, q = 256 + (r - 256 + 1 + rng() % 255) % 256;
                    const size_t c = rng() % 16, d = (c + 1 + rng() % 15) % 16;
                    char* B = lab.at(r, 0, c);
                    char* A = kind == 0 ? lab.at(r, 0, d) : kind == 1 ? lab.at(q, 0, d) : lab.at(q, 5, d);
                    (void)*(volatile char*)A;               // fill the TLB
                    (void)*(volatile char*)B;
                    _mm_clflush(A);
                    _mm_clflush(B);
                    _mm_mfence();
                    spin(u64(1000 * ghz));
                    const u64 start = __rdtsc();
                    _mm_prefetch(A, _MM_HINT_T0);
                    while (__rdtsc() < start + u64(wait * ghz)) {}
                    ns.push_back(timed_load(B) / ghz);
                }
                if (read(fd, b, 24) != 24) die("counter read failed");
                close(fd);
                if (kind == 0) pre = double(b[0] - a[0]) / count;
                std::sort(ns.begin(), ns.end());
                med[kind] = quantile(ns, .5);
                static const char* names[] = {"same_row", "other_row", "other_bank"};
                fprintf(f, "%d,%d,%s,%.1f,%.1f,%.1f,%.2f\n", readers, wait, names[kind], med[kind], quantile(ns, .1), quantile(ns, .9), double(b[0] - a[0]) / count);
            }
            printf("%7d %8d | %9.1f %9.1f %10.1f | %.2f\n", readers, wait, med[0], med[1], med[2], pre);
        }
    }
    fclose(f);
}
