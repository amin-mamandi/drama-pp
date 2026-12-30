# DDR5: where do writes wait between the core and the WPQ?

**Answer:** in the same places as on HBM2e. One bank takes about 0.70 GB/s of writes. When it gets more, the WPQ (40 entries) and the TOR (26 entries per CHA) fill. The CHA ingress queue and the store buffer fill next. One writer thread then reduces the L3-hit throughput of another core from 446 to 15 reads/us. **Reads of HBM2e also slow down**, from 19 to about 2 reads/us.

This is the same test as on HBM2e: [method and code](../../hbm2e/10-core-to-wpq/README.md). That page explains the CHA, the TOR and the ingress queue. The setup is in [ddr5/README.md](../README.md#controller-tests).

## Queue sizes

| Stage | DDR5 | HBM2e |
|---|---|---|
| Fill buffers of the core | 16 | 16 |
| TOR of a CHA, writes | 26 (95% of the time, never 27) | 26 |
| CHA ingress queue | about 31 per CHA, about 7 per writing thread | the same |
| WPQ | 40 | 64 |
| One bank with random rows | one write per 91.5 ns | one write per 61 ns |
| Writes in the path when the core stalls (one CHA) | about 181 | 204-208 |
| Time in a full TOR, one CHA / all ten | 2.3 us / 15-19 us | 1.6 us / 8-11 us |

The path holds about 25 fewer writes than on HBM2e. The WPQ is 24 entries smaller, so the rest of the path is the same.

## Reads of one other core

The values are reads/us, from run 1. Run 2 is within 2 reads/us, or within 1% for L3 hits:

| Load on one DDR5 bank | L3 hits | HBM2e | DDR5, other channel | DDR5, other bank |
|---|---|---|---|---|
| none | 446 | 19 | 19 | 19 |
| 1 writer, 0.66 GB/s (WPQ not full) | 444 | 19 | 19 | 16 |
| **1 writer, WPQ full, one CHA** | 63 | 9 | 9 | 7 |
| **1 writer, WPQ full, all CHAs** | **15** | **2** | **1** | **1** |
| 4 writers, WPQ full, all CHAs | 7 | under 1 | under 1 | under 1 |
| 10 readers, all CHAs | 444 | 19 | 18 | 4 |
| 10 readers, one CHA | 2 | 2 | 2 | 2 |

- **Latency with one writer on one CHA** (median): an L3 hit in that CHA takes 727 ns instead of 38 ns. On HBM2e it takes about 500 ns. The DDR5 bank is slower, so each place in the queue costs more time.
- A core in the next SNC cluster that reads its own L3 slices keeps its median of 39 ns.

## Reasoning

- **The cause is in the CHA, not in the memory type.** The TOR and the ingress queue have the same limits for both memories. A full DDR5 bank therefore delays HBM2e reads, and a full HBM2e bank delays DDR5 reads.
- **The limit is again sharp.** At 0.66 GB/s, 6% below the maximum of the bank, L3 hits and other channels keep their speed.
- **Two CHAs again get equal shares** of the full WPQ: 5.5 writes/us each, with 1, 2 or 3 threads against 1.
- **Reads through one CHA are worse than writes.** Ten readers of one bank also fill the TOR, and L3 hits fall to 2-3 reads/us.

## Limits

- In run 2 the path held 162 writes, not 181. Three more runs gave 179-184. We do not know the cause.
- The limits of the [HBM2e test](../../hbm2e/10-core-to-wpq/README.md) also apply here.

## Figures

| Figure | Shows |
|---|---|
| [queue-fill.pdf](queue-fill.pdf) | highest level of the WPQ, the TOR and the ingress queue, against the burst size |
| [tor-level.pdf](tor-level.pdf) | share of time with at least N writes in the TOR |
| [other-core-reads.pdf](other-core-reads.pdf) | reads per second of another core under three loads, compared with idle |

## Files

`./run.sh` repeats the test and the plots. The code and `plot.py` are in [hbm2e/10-core-to-wpq](../../hbm2e/10-core-to-wpq/README.md). The data is in `logs/*.csv` and `logs/log.txt`. `logs/run2/` is a second run.
