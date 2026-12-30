# What do the counters show when a TOR is full?

**Answer:** the reject counters of the CHA show **nothing** for writes: 30 requests wait at a full TOR, and none counts as rejected. Use the TOR and ingress occupancy instead. The TOR also has **more than 26 entries**: other requests briefly bring it to 30, but full-line writes never use more than 26.

This continues [test 10](../10-core-to-wpq/README.md), which explains the CHA, the TOR and the ingress queue. The setup is in [common/README.md](../common/README.md).

## Methodology

- **Load on one CHA:** 1 or 4 writers, or 8 readers, all use one HBM bank. "Evictors" are cores that store to many other HBM2e lines. Dirty lines then leave their L2 caches. This adds stores and writebacks to the same CHA.
- **Rejects:** we count all 16 reasons of `RxC_IRQ0_REJECT` (`0x18`) and `RxC_IRQ1_REJECT` (`0x19`), and the total (`RxC_INSERTS.IRQ_REJ`, `0x13` umask 2).
- **TOR levels:** we measure the share of time with at least N entries, for all requests, and for full-line writes only.

## Results

| Load | TOR | Ingress queue | Requests/us | Rejected/us | Reason seen |
|---|---|---|---|---|---|
| 1 writer, WPQ not full | 1.9 | 0 | 15 | 0 | - |
| **4 writers, WPQ full** | **25.9** | **30** | 16 | **0** | none |
| 8 readers | 25.6 | 25 | 42 | 6.4-6.8 | same address (0.2-0.5/us) |
| 6 evictors | 4.1 | 0.2 | 113-117 | 0.2 | same address |
| 4 writers and 1 evictor | 25.9 | 31 | 17 | 0-0.01 | none |

The table gives the share of time with at least N entries:

| Load | 26 | 27 | 28 | 30 |
|---|---|---|---|---|
| 4 writers, all requests | 92% | 0.01-0.04% | 0 | at most 0.0001% |
| 8 readers, all requests | 80% | 1.2% | 0.001% | 0 |
| 4 writers and 1 evictor, all requests | 92% | 0.01-0.07% | 0.008% | 0.003% |
| **any load, full-line writes only** | up to 92% | **0** | **0** | **0** |

## Reasoning

- **A full TOR is not a "reject".** A reject seems to mean that the CHA tried a request and had to stop, for example because another request uses the same address. With a full TOR, the CHA does not even try the requests. So these counters cannot detect the problem of test 10.
- **26 is a limit for ordinary requests, not the size of the table.** Some requests get past it. They appear with stores, writebacks and line flushes, so entries kept for such requests are a likely reason. We do not know which type uses them.
- **The extra entries do not help other cores.** They are used at most about 1% of the time. Stores of the evictors still fall from about 78 to 2 per us when the WPQ is full.

## Limits

- The threshold field of a CHA counter ends at 31. The TOR has at least 30 entries, but this method cannot find the full size.
- We measure the reasons one after another, so their sum does not have to equal the total. For readers, most rejects have no reason in these two lists.
- We did not test I/O requests.
- [DDR5](../../ddr5/12-full-tor/README.md) gives the same limits.

## Figures

| Figure | Shows |
|---|---|
| [tor-level.pdf](tor-level.pdf) | share of time with at least N requests in the TOR of one CHA, for four loads |

## Files

`run.sh`: builds and runs the test, then plots. `test.cpp`, `plot.py`: the test and its plots. `logs/log.txt`, `logs/rejects.csv`, `logs/levels.csv`: results. `logs/run2/`: a second, identical run.
