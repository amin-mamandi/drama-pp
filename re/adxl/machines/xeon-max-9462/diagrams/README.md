# Diagrams: from the cores to an HBM2e bank

Each figure is a PDF that fits one column of a two-column paper (8.45 cm) without scaling. `./build.sh` builds them from the `.tex` files (needs `pdflatex` with TikZ). The queue colors are the same as in the plots: WPQ blue, TOR orange, CHA ingress green, read queue purple.

| Figure | Shows |
|---|---|
| [chip.pdf](chip.pdf) | the 8 x 8 mesh with 32 cores and 40 CHAs, the four SNC clusters and their memories |
| [datapath.pdf](datapath.pdf) | the path of reads and writes through every queue, with sizes and latencies |
| [hbm-node.pdf](hbm-node.pdf) | one HBM2e node: 4 controllers, 2 channels, 2 pseudo-channels, 32 banks |
| [address-map.pdf](address-map.pdf) | which physical address bits select what. Dots on one line are XORed. Subtract `0x80000000` from the address first |
| [full-write-queue.pdf](full-write-queue.pdf) | one flooded bank, and an L3 hit of another core that has to wait |

## The steps in `datapath.pdf`

1. **Core.** A load looks in the L1 cache. A miss takes one of 16 fill buffers and then looks in the L2 cache. A non-temporal write goes from the store buffer through a fill buffer, and leaves the core as one full line.
2. **Mesh to the CHA.** A hash of the address picks one of the 10 CHAs of the SNC cluster. The request waits in its ingress queue, which is served in order.
3. **TOR.** The request gets one of 26 entries. L3 hits need an entry too. A read that hits returns its data from the L3 slice. A miss, and every write, goes on to memory.
4. **Controller queues.** Reads go to the read queue (35 entries), writes to the write queue (64). Each pseudo-channel has its own pair.
5. **Scheduling.** Reads go first. Writes go in drains: these start at 55 writes, or when a write has waited about 4 us, and stop at about 45.
6. **Bank.** Writes to random rows of one bank take 61 ns each. When a program writes faster, the queues fill from step 5 back to step 1.

## The steps in `full-write-queue.pdf`

The numbers give the order in which the queues fill: bank, WPQ, TOR, ingress queue, store buffer. Then the L3 hit of the other core waits behind the writes in the ingress queue, although its data is ready. The times are for one writer and one CHA ([test 13](../hbm2e/13-l3-hit-wait/README.md)), the DDR5 rate is for one writer over all CHAs ([test 10](../hbm2e/10-core-to-wpq/README.md)).

## Where the numbers come from

| Number | Source |
|---|---|
| Place of cores and CHAs | measured: [CHA map](../cha-map/README.md) |
| Fill buffers, ingress queue, TOR, latencies | measured: [test 10](../hbm2e/10-core-to-wpq/README.md), [test 12](../hbm2e/12-full-tor/README.md) |
| Store buffer: 112 | Intel documentation. Our measurement (about 110) fits |
| Read queue, write queue, drain rules | measured: [test 2](../hbm2e/2-read-queue-depth/README.md), [test 7](../hbm2e/7-write-priority/README.md), [RESULTS.md](../RESULTS.md). The low mark (45) is an estimate |
| Banks and address bits | BIOS and timing: [HBM2e page](../hbm2e/README.md). The row size (1 KB) comes from the BIOS only |
| Cache sizes | `lscpu`. An L3 slice is 75 MB / 40 |

**Not measured:** the sides of the chip where the memories are drawn, the L2 queue between the core and the mesh (left out), and the inside of the scheduler.
