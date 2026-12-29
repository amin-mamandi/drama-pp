// When does a waiting write get a higher priority?
//
// The counters used here are not in Intel's event list. scan.cpp found them. This
// test checks what they mean: it makes writes wait a known time.
#include "../common/lab.h"

struct Event { const char* name; u64 config; };
static const std::vector<Event> kEvents = {
    {"wr_class1", 0x0127}, {"wr_class2", 0x0227}, {"wr_class3", 0x0427},      // write commands by class
    {"rd_class1", 0x0126}, {"rd_class2", 0x0226}, {"rd_class3", 0x0426},      // read commands by class
    {"mode_normal", 0x0107}, {"mode_level", 0x0407}, {"mode_age", 0x0807},    // all commands by mode
    {"starts_age", 0x0150}, {"starts_level", 0x0250}, {"forced_cycles", 0x0252},
    {"age_1", 0x0114}, {"age_2", 0x0214}, {"age_3", 0x0414}, {"age_4", 0x0814},     // writes by age class
    {"inserts", 0x0120}, {"occupancy", 0x82}};

static std::vector<double> read_all(const Unit& u, int ms) {
    std::vector<double> r;
    for (size_t i = 0; i < kEvents.size(); i += 3) {
        std::vector<std::pair<Unit, u64>> e;
        for (size_t k = i; k < std::min(i + 3, kEvents.size()); ++k) e.push_back({u, kEvents[k].config});
        for (double x : rates(e, ms)) r.push_back(x * 1e-6);
    }
    return r;
}
static void header(FILE* f, const char* first) {
    fprintf(f, "%s", first);
    printf("%s", first);
    for (const Event& e : kEvents) { fprintf(f, ",%s", e.name); printf(" %s", e.name); }
    fprintf(f, "\n");
    printf("\n");
}

static std::atomic<int> g_burst(0);         // writes per burst
static std::atomic<bool> g_stop(false);
__attribute__((target("avx512f"))) static void burster(int cpu, const Lines& rows, u64 period) {
    pin(cpu);
    size_t i = 0;
    u64 next = __rdtsc();
    while (!g_stop) {
        while (__rdtsc() < next) _mm_pause();
        next = std::max<u64>(next + period, __rdtsc());
        for (int k = g_burst; k > 0; --k) { write_line(rows[i]); i = (i + 1) % rows.size(); }
        _mm_sfence();
    }
}

// One read at a time to other rows of the same bank: makes the writes wait longer.
__attribute__((target("clflushopt"))) static void slow_down(int cpu, Lines rows) {
    pin(cpu);
    while (!g_stop) (void)probe(rows, 2000);
}

int main() {
    Lab lab = make_lab(kProbeCpu);
    if (lab.pch) die("this test needs pseudo-channel 0; run it again");
    const double ghz = tsc_ghz();

    // Part 1: bursts of writes to one bank. They leave one after the other, so write k
    // waits k times as long as the first one. Same-bank readers change that time.
    const Lines burst_rows(lab.rows.begin(), lab.rows.begin() + 256), read_rows(lab.rows.begin() + 256, lab.rows.end());
    FILE* f = open_csv("bursts.csv");
    printf("part 1: events per burst\n");
    header(f, "bank_readers,burst");
    const double period = 25;                           // us between bursts
    for (int slow : {0, 1, 2}) {
    g_stop = false;
    std::vector<std::thread> t;
    t.emplace_back(burster, kWriterCpu[0], std::cref(burst_rows), u64(period * 1000 * ghz));
    for (int i = 0; i < slow; ++i) t.emplace_back(slow_down, kReaderCpus[i + 1], read_rows);
    for (int n : {1, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 24, 28, 32, 36, 40, 44, 48, 52, 56, 60, 64, 72, 80, 96}) {
        g_burst = n;
        usleep(1000);
        const std::vector<double> r = read_all(lab.unit, 30);
        fprintf(f, "%d,%d", slow, n);
        printf("%d %5d", slow, n);
        for (double x : r) { fprintf(f, ",%.4f", x * period); printf(" %8.2f", x * period); }
        fprintf(f, "\n");
        printf("\n");
    }
    g_stop = true;
    for (auto& x : t) x.join();
    }
    fclose(f);

    // High mark: level-triggered drains per burst, next to how many bursts reach level N.
    f = open_csv("high-mark.csv");
    fprintf(f, "burst,level_drains_per_burst,level,bursts_that_reach_it\n");
    printf("high mark: per burst, level-triggered drains, then rises to level %d ... %d\n", kMarkFrom, kQueue);
    g_stop = false;
    std::thread t(burster, kWriterCpu[0], std::cref(burst_rows), u64(period * 1000 * ghz));
    for (int n = kMarkFrom + 2; n <= kQueue + 4; ++n) {
        g_burst = n;
        usleep(1000);
        const double starts = rates({{lab.unit, 0x0250}}, 60)[0] * period * 1e-6;
        printf("%3d %6.3f |", n, starts);
        for (int level = kMarkFrom; level <= kQueue; ++level) {
            const double x = rates({{lab.unit, kOccupancy[0] | at_least(level) | kEdge}}, 25)[0] * period * 1e-6;
            fprintf(f, "%d,%.4f,%d,%.4f\n", n, starts, level, x);
            printf(" %5.2f", x);
        }
        printf("\n");
    }
    g_stop = true;
    t.join();
    fclose(f);

    // Part 2: writes at a set rate while reads are pending.
    const size_t parts = kReaderCpus.size() + 2;
    Load load;
    load.threads.emplace_back(writer, std::ref(load), kWriterCpu[0], lab.lines(0, parts));
    for (size_t i = 0; i < kReaderCpus.size(); ++i)
        load.threads.emplace_back(reader, std::ref(load), int(i), kReaderCpus[i], lab.lines(i + 1, parts));
    f = open_csv("rates.csv");
    printf("part 2: million events per second\n");
    header(f, "readers,gap_cycles");
    for (int readers : {0, 6, 12})
        for (int gap : {50000, 15000, 5000, 2500, 1200, 800, 400, 250, 200, 180, 170, 160, 140, 120, 100, 85, 70}) {
            load.readers = readers;
            load.gap = gap;
            usleep(3000);
            const std::vector<double> r = read_all(lab.unit, gap >= 5000 ? 40 : 15);
            fprintf(f, "%d,%d", readers, gap);
            printf("%2d %6d", readers, gap);
            for (double x : r) { fprintf(f, ",%.4f", x); printf(" %8.3f", x); }
            fprintf(f, "\n");
            printf("\n");
        }
    fclose(f);

    // Part 3: documented counters for requests that the CHA sends as high priority (ISOCH).
    load.gap = 85;
    std::vector<double> sum(6);
    const std::vector<u64> cha = {0x0159, 0x0259, 0x015b, 0x045b, 0x025b, 0x085b};
    for (const Unit& u : find_units("uncore_cha"))
        for (size_t i = 0; i < cha.size(); i += 2) {
            const std::vector<double> r = rates({{u, cha[i]}, {u, cha[i + 1]}}, 5);
            sum[i] += r[0] * 1e-6;
            sum[i + 1] += r[1] * 1e-6;
        }
    printf("part 3: all CHAs, million per second: reads %.1f, ISOCH reads %.3f, writes %.1f, ISOCH writes %.3f, partial writes %.3f, ISOCH partial writes %.3f\n",
           sum[0], sum[1], sum[2], sum[3], sum[4], sum[5]);
}
