// Which CHA (home agent, one per L3 slice) serves an address, and where each CHA is on the chip.
//   cha_map hash      CHA of a line as a function of its address; root adds the bits above 20
//   cha_map routes    tiles that a request and its answer pass, for every core and CHA
//   cha_map latency   L3 hit latency from every core to every CHA
#include <numaif.h>
#include <sys/syscall.h>
#include <fcntl.h>
#include "../../../wpq_common.h"

static FILE* open_csv(const char* name) { FILE* f = fopen(name, "w"); if (!f) die(std::string("cannot write ") + name); return f; }

static const int kChas = 40, kCores = 32, kClusters = 4, kPerCluster = 10;
static const u64 kWriteInserts = 0x35 | (0xc867ff01ull & 255) << 8 | (0xc867ff01ull >> 8) << 32;    // TOR_INSERTS.IA_WCILF
static const size_t kPageLines = kPage / 64;

static std::vector<Unit> units() {                      // sorted by CHA number
    std::vector<Unit> u = find_units("uncore_cha");
    std::sort(u.begin(), u.end(), [](const Unit& a, const Unit& b) { return std::stoi(a.name.substr(11)) < std::stoi(b.name.substr(11)); });
    if (u.size() != size_t(kChas)) die("this program expects 40 CHAs");
    return u;
}

static char* pages_on(int node, size_t pages) {
    void* p = mmap(nullptr, pages * kPage, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_HUGETLB | (21 << 26), -1, 0);
    unsigned long mask = 1UL << node;
    if (p == MAP_FAILED || syscall(SYS_mbind, p, pages * kPage, MPOL_BIND, &mask, 64, 0)) die("no huge pages on node " + std::to_string(node));
    memset(p, 1, pages * kPage);
    return static_cast<char*>(p);
}

// CHA of a line: write it many times and see which CHA of its cluster counts the requests.
class ChaOf {
    std::vector<int> fd;
    static u64 value(int f) { u64 v[3]; if (read(f, v, 24) != 24) die("counter read failed"); return v[0]; }
public:
    ChaOf() { for (const Unit& u : units()) fd.push_back(open_counter(u, kWriteInserts)); }
    ~ChaOf() { for (int f : fd) close(f); }
    int operator()(char* p, int cluster) const {
        for (int attempt = 0; attempt < 5; ++attempt) {
            u64 before[kPerCluster];
            for (int i = 0; i < kPerCluster; ++i) before[i] = value(fd[cluster * kPerCluster + i]);
            for (int i = 0; i < 40; ++i) { write_line(p); _mm_sfence(); }
            u64 top = 0, sum = 0;
            int best = -1;
            for (int i = 0; i < kPerCluster; ++i) {
                const u64 d = value(fd[cluster * kPerCluster + i]) - before[i];
                sum += d;
                if (d > top) { top = d; best = i; }
            }
            if (top >= 36 && top * 10 > sum * 8) return cluster * kPerCluster + best;
        }
        return -1;
    }
};

static u64 physical(const char* p) {                    // 0 without root
    const int f = open("/proc/self/pagemap", O_RDONLY);
    u64 v = 0;
    if (f < 0) return 0;
    if (pread(f, &v, 8, off_t(uintptr_t(p) / 4096 * 8)) != 8) v = 0;
    close(f);
    return (v & ((1ull << 55) - 1)) * 4096;
}

static int hash() {
    const ChaOf cha_of;
    const size_t pages = 160;
    std::vector<int> table;                             // CHA (within its cluster) for each hash value
    std::vector<int> mask(15, -1);                      // hash bits that line-number bit k flips
    for (int k = 0; k < 7; ++k) mask[k] = 1 << k;
    auto low = [&](size_t line) { int h = 0; for (int k = 0; k < 15; ++k) if (line >> k & 1) h ^= mask[k]; return h; };
    FILE* f = open_csv("pages.csv");
    fprintf(f, "node,physical_page,hash_constant\n");
    std::mt19937_64 rng(1);
    size_t tested = 0, wrong = 0;
    bool root = true;
    for (int node = 0; node < 8; ++node) {
        const int cluster = node % 4;
        pin(cluster * 8 + 1);
        char* p = pages_on(node, pages);
        auto local = [&](size_t page, size_t line) { return cha_of(p + page * kPage + line * 64, cluster) - cluster * kPerCluster; };
        if (node == 0) {                                // learn the table and the bits inside a page from one page
            std::vector<int> c;
            for (size_t l = 0; l < kPageLines; ++l) c.push_back(local(0, l));
            table.assign(c.begin(), c.begin() + 128);
            for (int k = 7; k < 15; ++k)
                for (int m = 0; m < 128; ++m) {
                    size_t same = 0;
                    for (size_t l = 0; l < 128; ++l) same += c[1u << k | l] == table[l ^ m];
                    if (same == 128) { if (mask[k] >= 0) die("the table is not unique"); mask[k] = m; }
                }
            for (int k = 7; k < 15; ++k) if (mask[k] < 0) die("no XOR mask fits address bit " + std::to_string(k + 6));
            // The hash of one page is known only up to a constant. Pick the smallest table, so that runs agree.
            int shift = 0;
            auto shifted = [&](int m) { std::vector<int> t; for (int i = 0; i < 128; ++i) t.push_back(table[i ^ m]); return t; };
            for (int m = 1; m < 128; ++m) if (shifted(m) < shifted(shift)) shift = m;
            table = shifted(shift);
            size_t bad = 0;
            for (size_t l = 0; l < kPageLines; ++l) bad += c[l] != table[low(l) ^ shift];
            printf("one page: %zu of %zu lines fit a table of 128 entries and XORs of address bits 6-20\n", kPageLines - bad, kPageLines);
        }
        for (size_t page = 0; page < pages; ++page) {   // each page only adds a constant to the hash
            int c[128], constant = -1, fits = 0;
            for (int l = 0; l < 128; ++l) c[l] = local(page, l);
            for (int m = 0; m < 128; ++m) {
                int same = 0;
                for (int l = 0; l < 128; ++l) same += c[l] == table[l ^ m];
                if (same == 128) { constant = m; ++fits; }
            }
            if (fits != 1) die("a page does not fit the table");
            for (int i = 0; i < 100; ++i) {
                const size_t l = rng() % kPageLines;
                ++tested;
                wrong += local(page, l) != table[low(l) ^ constant];
            }
            const u64 pa = physical(p + page * kPage);
            root = root && pa;
            fprintf(f, "%d,0x%llx,%d\n", node, (unsigned long long)pa, constant);
        }
        munmap(p, pages * kPage);
    }
    fclose(f);
    printf("%zu pages on 8 nodes: %zu of %zu random lines predicted\n", pages * 8, tested - wrong, tested);
    f = open_csv("table.csv");
    fprintf(f, "hash,cha_in_cluster\n");
    for (int i = 0; i < 128; ++i) fprintf(f, "%d,%d\n", i, table[i]);
    fclose(f);
    f = open_csv("bits.csv");
    fprintf(f, "address_bit,hash_mask\n");
    for (int k = 0; k < 15; ++k) fprintf(f, "%d,%d\n", k + 6, mask[k]);
    fclose(f);
    printf("physical addresses: %s\n", root ? "known, solve.py finds the bits above 20" : "hidden (needs root), so the bits above 20 stay unknown");
    return 0;
}

static inline void demote(char* p) { asm volatile("cldemote %0" : "+m"(*p)); }      // L2 -> L3

static std::vector<std::vector<char*>> lines_of_chas(size_t want) {
    const ChaOf cha_of;
    std::vector<std::vector<char*>> l(kChas);
    for (int c = 0; c < kClusters; ++c) {
        pin(c * 8 + 1);
        char* p = pages_on(c, 1);
        for (size_t i = 0; i < 20 * want; ++i) {
            const int k = cha_of(p + i * 64, c);
            if (k >= 0 && l[k].size() < want) l[k].push_back(p + i * 64);
        }
    }
    for (const auto& x : l) if (x.size() < want) die("too few lines for one CHA");
    return l;
}

static int latency() {
    const auto lines = lines_of_chas(200);
    FILE* f = open_csv("latency.csv");
    fprintf(f, "core,cha,cycles\n");
    // The first pass is thrown away: the clock of the mesh rises during the first half second.
    for (int pass = 0; pass < 2; ++pass) for (int core = 0; core < kCores; ++core) {
        pin(core);
        for (int k = 0; k < kChas; ++k) {
            for (char* p : lines[k]) _mm_clflush(p);    // no copy in another core's L2
            _mm_mfence();
            std::vector<unsigned> t;
            for (int r = 0; r < 8; ++r) for (char* p : lines[k]) {
                unsigned aux;
                (void)*(volatile char*)p;
                _mm_lfence();
                demote(p);
                for (int i = 0; i < 6; ++i) _mm_pause();
                _mm_lfence();
                const u64 t0 = __rdtsc();
                _mm_lfence();
                (void)*(volatile char*)p;
                t.push_back(unsigned(__rdtscp(&aux) - t0));
            }
            std::sort(t.begin(), t.end());
            double s = 0;
            const size_t a = t.size() / 10, b = t.size() * 6 / 10;      // mean without the slow tail
            for (size_t i = a; i < b; ++i) s += t[i];
            if (pass) fprintf(f, "%d,%d,%.2f\n", core, k, s / (b - a));
        }
    }
    fclose(f);
    return 0;
}

// Each mesh stop counts what passes it. These events are not in Intel's list for this CPU; the
// numbers are those of earlier Xeons. Umasks 1, 2, 4, 8: direction and even/odd ring.
static int routes() {
    const auto lines = lines_of_chas(200);
    const std::vector<Unit> cha = units();
    std::atomic<int> core(-1), target(0);
    std::atomic<u64> loads(0), ready(0);
    std::atomic<bool> stop(false);
    std::thread t([&] {                                 // read lines of one CHA again and again: L3 hits
        int c = -1, k = -1;
        while (!stop) {
            const int nc = core, nk = target;
            if (nc < 0) continue;
            auto pass = [&] { for (char* p : lines[k]) { (void)*(volatile char*)p; demote(p); } };
            if (nc != c || nk != k) {
                pin(nc);
                c = nc; k = nk;
                for (char* p : lines[k]) _mm_clflush(p);
                _mm_mfence();
                for (int i = 0; i < 3; ++i) pass();
                ++ready;
            }
            pass();
            loads += lines[k].size();
        }
    });
    FILE* f = open_csv("routes.csv");
    fprintf(f, "core,cha,event,stop,per_load\n");
    for (int event : {0xb0, 0xb1, 0xb6, 0xb9}) {
        std::vector<int> fd;
        for (const Unit& u : cha) for (int um : {1, 2, 4, 8}) fd.push_back(open_counter(u, event | um << 8));
        auto values = [&] {
            std::vector<double> x;
            for (int d : fd) { u64 v[3]; if (read(d, v, 24) != 24) die("counter read failed"); x.push_back(double(v[0])); }
            return x;
        };
        for (int c = 0; c < kCores; ++c) for (int k = 0; k < kChas; ++k) {
            const u64 before = ready;
            target = k;
            core = c;
            while (ready == before) usleep(50);         // the loader may see the new target first; then it is ready twice
            usleep(150);
            const u64 n0 = loads;
            const std::vector<double> a = values();
            usleep(700);
            const std::vector<double> b = values();
            const double n = double(loads - n0);
            for (int i = 0; i < kChas; ++i) {
                double sum = 0;
                for (int u = 0; u < 4; ++u) sum += b[4 * i + u] - a[4 * i + u];
                if (sum / n > .25) fprintf(f, "%d,%d,0x%x,%d,%.2f\n", c, k, event, i, sum / n);
            }
        }
        for (int d : fd) close(d);
    }
    stop = true;
    t.join();
    fclose(f);
    return 0;
}

int main(int argc, char** argv) {
    const std::string mode = argc == 2 ? argv[1] : "";
    if (mode == "hash") return hash();
    if (mode == "routes") return routes();
    if (mode == "latency") return latency();
    fprintf(stderr, "usage: cha_map hash|routes|latency\n");
    return 2;
}
