// What does each kind of store cost in DRAM? One thread writes random lines of one
// pseudo-channel (HBM2e) or sub-channel (DDR5). The lines are not in any cache.
//   underfill read: the memory controller reads a line to complete a partial write
//   RFO:            the core reads a line before it changes it in its cache
#include "../../hbm2e/common/lab.h"

enum Kind { kAvx512, kAvx2, kEight, kPartial, kStore8, kStore64 };
static const char* const kNames[] = {"avx512_nt_64B", "avx2_nt_2x32B", "movnti_8x8B", "movnti_1x8B", "store_8B+clflushopt", "store_64B+clflushopt"};

__attribute__((target("avx512f,avx2,clflushopt"), noinline)) static void store(Kind k, char* p) {
    long long* q = reinterpret_cast<long long*>(p);
    switch (k) {
        case kAvx512: write_line(p); break;
        case kAvx2: for (int i = 0; i < 2; ++i) _mm256_stream_si256(reinterpret_cast<__m256i*>(p) + i, _mm256_set1_epi64x(7)); break;
        case kEight: for (int i = 0; i < 8; ++i) _mm_stream_si64(q + i, 7); break;
        case kPartial: _mm_stream_si64(q, 7); break;
        case kStore8: *static_cast<volatile long long*>(q) = 7; _mm_clflushopt(p); break;
        case kStore64: _mm512_store_si512(p, _mm512_set1_epi64(7)); asm volatile("" ::: "memory"); _mm_clflushopt(p); break;
    }
}

int main() {
    Lab lab = make_lab(kProbeCpu);
    const Lines lines = lab.lines(0, 1);
    const std::vector<Unit> chas = find_units("uncore_cha");
    for (char* p : lines) _mm_clflush(p);
    _mm_mfence();
    FILE* f = open_csv("store-types.csv");
    fprintf(f, "store,million_lines_per_s,normal_reads_per_line,underfill_reads_per_line,writes_per_line,full_writes_per_line,partial_writes_per_line,rfo_per_line\n");
    printf("per line written:      M lines/s | reads  underfill reads  writes | writes sent by the CHAs: full  partial | RFOs of the core\n");
    for (int k = 0; k < 6; ++k) {
        std::atomic<bool> stop(false);
        std::atomic<u64> done(0);
        std::thread t([&] {
            pin(kWriterCpu[0]);
            u64 n = 0;
            for (size_t i = 0; !stop.load(std::memory_order_relaxed); i = (i + 1) % lines.size()) {
                store(Kind(k), lines[i]);
                done.store(++n, std::memory_order_relaxed);
            }
            _mm_sfence();
        });
        usleep(5000);
        const u64 d0 = done;
        const u64 t0 = __rdtsc();
        const std::vector<double> c = rates({{lab.unit, 0xc305}, {lab.unit, 0xcc05}, {lab.unit, 0xf005}}, 60);
        std::vector<std::pair<Unit, u64>> e;
        for (const Unit& u : chas) { e.push_back({u, 0x055b}); e.push_back({u, 0x0a5b}); }
        const std::vector<double> w = rates(e, 60);
        // OFFCORE_REQUESTS.DEMAND_RFO on the writer's core
        const double rfo = rates({{Unit{"cpu", PERF_TYPE_RAW, kWriterCpu[0]}, 0x0421}}, 60)[0];
        const u64 d1 = done;
        const double per_s = (d1 - d0) / ((__rdtsc() - t0) / tsc_ghz() * 1e-9);
        stop = true;
        t.join();
        double full = 0, partial = 0;
        for (size_t i = 0; i < w.size(); i += 2) { full += w[i]; partial += w[i + 1]; }
        const double r = c[0] / kLineCommands / per_s, u = c[1] / kLineCommands / per_s, wr = c[2] / kLineCommands / per_s;
        printf("%-20s %8.1f | %5.2f %10.2f %12.2f | %18.2f %8.2f | %6.2f\n", kNames[k], per_s * 1e-6, r, u, wr, full / per_s, partial / per_s, rfo / per_s);
        fprintf(f, "%s,%.2f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f\n", kNames[k], per_s * 1e-6, r, u, wr, full / per_s, partial / per_s, rfo / per_s);
    }
    fclose(f);
}
