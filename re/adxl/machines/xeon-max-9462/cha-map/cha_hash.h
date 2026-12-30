// CHA (L3 slice) of a physical address on the Intel Xeon CPU Max 9462, SNC4, flat mode.
// Found by cha_map.cpp and solve.py; see README.md.
#ifndef CHA_HASH_H
#define CHA_HASH_H
#include <stdint.h>

// Hash value 0-127. Every node uses the same hash.
static inline int cha_hash(uint64_t physical) {
    static const uint64_t mask[7] = {
        0x0a1ae7be040, 0x1435cf7c080, 0x02717946100, 0x04e2f28c200,
        0x09c5e518400, 0x038bca30800, 0x1d0d73df000};
    int h = 0;
    for (int i = 0; i < 7; ++i) h |= __builtin_parityll(physical & mask[i]) << i;
    return h;
}

// node: NUMA node of the page (0-3 DDR5, 4-7 HBM2e)
static inline int cha_of_address(uint64_t physical, int node) {
    static const uint8_t table[128] = {
        0, 5, 0, 5, 3, 6, 3, 6, 1, 4, 1, 4, 2, 7, 2, 7,
        1, 4, 1, 4, 2, 7, 2, 7, 0, 5, 8, 9, 3, 6, 9, 8,
        4, 1, 4, 1, 7, 2, 7, 2, 5, 0, 9, 8, 6, 3, 8, 9,
        5, 0, 5, 0, 6, 3, 6, 3, 4, 1, 8, 9, 7, 2, 9, 8,
        4, 1, 4, 1, 7, 2, 7, 2, 5, 0, 5, 0, 6, 3, 6, 3,
        5, 0, 5, 0, 6, 3, 6, 3, 8, 9, 4, 1, 9, 8, 7, 2,
        0, 5, 0, 5, 3, 6, 3, 6, 9, 8, 1, 4, 8, 9, 2, 7,
        1, 4, 1, 4, 2, 7, 2, 7, 8, 9, 0, 5, 9, 8, 3, 6,
    };
    return 10 * (node % 4) + table[cha_hash(physical)];
}
#endif
