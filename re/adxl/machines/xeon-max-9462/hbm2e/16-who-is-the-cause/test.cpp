// Which core causes the harm: the one with the highest bandwidth, or the one that floods a bank?
// Part 1: streaming cores with a high bandwidth over all banks, and one core that floods one bank.
// Part 2: several cores that each write slowly to the same bank.
#include <memory>
#include "../common/victim.h"

// Copies its buffer line by line: a read and a non-temporal write. Counts bytes.
struct alignas(64) Streamer {
    std::atomic<bool> stop{false};
    std::atomic<u64> bytes{0};
    std::thread thread;
    __attribute__((target("avx512f"), noinline)) void run(int cpu, char* from, char* to, size_t size) {
        pin(cpu);
        u64 n = 0;
        while (!stop) for (size_t o = 0; o < size && !stop.load(std::memory_order_relaxed); o += 64) {
            _mm512_stream_si512(reinterpret_cast<__m512i*>(to + o), _mm512_load_si512(from + o));
            bytes.store(n += 128, std::memory_order_relaxed);
        }
    }
    void start(int cpu, char* from, char* to, size_t size) { thread = std::thread(&Streamer::run, this, cpu, from, to, size); }
    ~Streamer() { stop = true; if (thread.joinable()) thread.join(); }
};

int main() {
    Lab lab = make_lab(kProbeCpu);
    const double ghz = tsc_ghz();
    const Chas chas(lab);
    const Victim victim(lab, ghz);
    const Lines bank = random_lines(lab, 1);
    const size_t size = 64UL << 20;
    char* streams = allocate(8 * size);                             // on the tested node, all channels and banks

    FILE* f = open_csv("cores.csv");
    fprintf(f, "case,streamers,cause_gbps,stream_gbps_each,wpq,tor,ingress,l3_hits,other_memory\n");
    printf("\npart 1, GB/s of each core, and the victim\n%-34s | %6s %11s | %5s %6s %7s | %8s %s\n", "case", "cause", "streamer", "WPQ", "TOR", "ingress", "L3 hits", kOtherMemory);
    struct Case { const char* name; int streamers; bool cause; double offered; };
    for (const Case& c : std::vector<Case>{{"idle", 0, false, 0}, {"4 streamers", 4, false, 0}, {"cause", 0, true, 0}, {"4 streamers, cause", 4, true, 0},
             {"stop one streamer", 3, true, 0}, {"stop all streamers", 0, true, 0}, {"stop the cause", 4, false, 0}, {"slow the cause to 1.0 GB/s", 4, true, 1.0}, {"slow the cause to 0.9 GB/s", 4, true, 0.9}, {"slow the cause to 0.8 GB/s", 4, true, 0.8}}) {
        std::vector<std::unique_ptr<Streamer>> s;
        for (int i = 0; i < c.streamers; ++i) { s.emplace_back(new Streamer); s.back()->start(kLoadCpus[1 + i], streams + 2 * i * size, streams + (2 * i + 1) * size, size); }
        Writer w;
        if (c.cause) w.start(kLoadCpus[0], bank, c.offered > 0 ? gap_for(c.offered, ghz) : 0);
        usleep(20000);
        const Queues q = queues(lab, chas);
        u64 b0 = 0, b1 = 0;
        const u64 w0 = w.written, t0 = __rdtsc();
        for (auto& x : s) b0 += x->bytes;
        const double hits = victim.rate(victim.targets[0]), other = victim.rate(victim.targets[1]);
        const double ns = (__rdtsc() - t0) / ghz;
        for (auto& x : s) b1 += x->bytes;
        const double cause = (w.written - w0) * 64 / ns, each = c.streamers ? (b1 - b0) / ns / c.streamers : 0;
        printf("%-34s | %6.2f %11.2f | %5.1f %6.1f %7.1f | %8.1f %.1f\n", c.name, cause, each, q.wpq, q.tor, q.ingress, hits, other);
        fprintf(f, "\"%s\",%d,%.3f,%.3f,%.2f,%.2f,%.2f,%.2f,%.2f\n", c.name, c.streamers, cause, each, q.wpq, q.tor, q.ingress, hits, other);
    }
    fclose(f);

    f = open_csv("small-writers.csv");
    fprintf(f, "writers,offered_total_gbps,write_gbps,each_gbps,wpq,tor,ingress,l3_hits,other_memory\n");
    printf("\npart 2, writers that share one bank\n%7s %8s | %6s %6s | %5s %6s %7s | %8s %s\n", "writers", "offered", "total", "each", "WPQ", "TOR", "ingress", "L3 hits", kOtherMemory);
    for (int n : {1, 2, 4, 8}) for (double offered : {.6, .8, .9, 1., 1.05, 1.1, 1.2, 1.5, 2.}) {
        std::vector<std::unique_ptr<Writer>> w;
        for (int i = 0; i < n; ++i) { w.emplace_back(new Writer); w.back()->start(kLoadCpus[i], every(bank, i, n), gap_for(offered / n, ghz)); }
        usleep(10000);
        const Queues q = queues(lab, chas);
        const double hits = victim.rate(victim.targets[0]), other = victim.rate(victim.targets[1]);
        printf("%7d %8.2f | %6.2f %6.3f | %5.1f %6.1f %7.1f | %8.1f %.1f\n", n, offered, q.gbps, q.gbps / n, q.wpq, q.tor, q.ingress, hits, other);
        fprintf(f, "%d,%.2f,%.3f,%.4f,%.2f,%.2f,%.2f,%.2f,%.2f\n", n, offered, q.gbps, q.gbps / n, q.wpq, q.tor, q.ingress, hits, other);
    }
    fclose(f);
}
