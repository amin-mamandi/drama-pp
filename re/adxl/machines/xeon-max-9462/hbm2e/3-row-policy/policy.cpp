// Page policy: does every hit restart the timer that closes a row, does the policy
// adapt, and which precharges close the rows?
//
// One thread reads (or writes) at a fixed interval, without waiting for the data.
//   one_row: the 16 lines of one row in turn, for the whole test
//   random:  random rows of the same bank
#include "../common/lab.h"

static std::atomic<bool> g_stop(false);
__attribute__((target("avx512f,clflushopt"), noinline)) static void paced(int cpu, Lines l, u64 gap, bool write) {
    pin(cpu);
    size_t i = 0;
    const size_t n = l.size();
    u64 next = __rdtsc();
    while (!g_stop.load(std::memory_order_relaxed)) {
        while (__rdtsc() < next) {}
        next = std::max<u64>(next + gap, __rdtsc());
        if (write) { write_line(l[i]); _mm_sfence(); }
        else { _mm_prefetch(l[i], _MM_HINT_T0); _mm_clflushopt(l[(i + n / 2) % n]); }
        i = (i + 1) % n;
    }
}

int main() {
    Lab lab = make_lab(kProbeCpu);
    if (lab.pch) die("this test needs pseudo-channel 0; run it again");
    const double ghz = tsc_ghz();
    FILE* f = open_csv("policy.csv");
    fprintf(f, "kind,pattern,interval_ns,lines_per_us,lines_per_activation,auto_precharge_share,precharge_conflict_per_activation,precharge_idle_per_activation\n");
    printf("%-6s %-8s %8s | %9s %9s | %s\n", "kind", "pattern", "every ns", "lines/us", "lines/ACT", "commands with auto-precharge | precharges per ACT: conflict, idle (page table)");
    for (int w : {0, 1})
        for (int random : {0, 1})
            for (int ns : {30, 40, 50, 60, 70, 75, 80, 85, 90, 100, 110, 120, 130, 150, 200, 400, 1000}) {
                if (random && ns < 60) continue;
                Lines l;
                if (random) for (size_t r = 0; r < lab.rows.size(); ++r) l.push_back(lab.at(r, 0));
                else for (size_t c = 0; c < 16; ++c) l.push_back(lab.at(0, 0, c));
                g_stop = false;
                std::thread t(paced, kWriterCpu[0], l, u64(ns * ghz), w);
                usleep(2000);
                const Unit& u = lab.unit;
                // CAS_COUNT: regular and with auto-precharge. PRE_COUNT.PCH0: read, write, page table.
                const std::vector<double> c = rates({{u, w ? 0xd005 : 0xc105}, {u, w ? 0xe005 : 0xc205}, {u, kActAll}}, 20);
                const std::vector<double> p = rates({{u, w ? 0x0203 : 0x0103}, {u, 0x0803}, {u, w ? 0x0120 : 0x0110}}, 20);
                g_stop = true;
                t.join();
                const double lines = p[2], act = c[2];
                printf("%-6s %-8s %8d | %9.2f %9.2f | %5.1f%% | %5.2f %5.2f\n", w ? "write" : "read", random ? "random" : "one_row", ns, lines * 1e-6, lines / act,
                       100 * c[1] / (c[0] + c[1]), p[0] / act, p[1] / act);
                fprintf(f, "%s,%s,%d,%.3f,%.3f,%.4f,%.4f,%.4f\n", w ? "write" : "read", random ? "random" : "one_row", ns, lines * 1e-6, lines / act, c[1] / (c[0] + c[1]), p[0] / act, p[1] / act);
            }
    fclose(f);
}
