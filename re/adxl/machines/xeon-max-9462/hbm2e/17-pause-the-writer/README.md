# Does a short pause of the writers protect the victim?

**Answer:** yes, if the pause comes fast enough. In the best case, the writers stop for up to 2 us at a backlog of 64 writes. The victim then keeps **100%** of its L3 hits, and the writers keep **99.7%** of their rate. A software monitor is **too slow**: with 4 writers, it never brings the victim above 71%, even when the writers lose 60%.

This continues [test 10](../10-core-to-wpq/README.md), which explains the CHA, the TOR and the ingress queue. The setup is in [common/README.md](../common/README.md). The "victim" is one core that reads L3 hits or DDR5. It does not use the flooded bank.

## Methodology

1 or 4 threads flood one bank, with one of these controls:

- **monitor:** a thread reads the WPQ level about every 3-12 us. At 48 or more entries, it stops all writers for a fixed time. This is a real feedback loop in software.
- **fast:** each writer computes the backlog of the bank from its own writes and the speed of the bank (61 ns per write). Then it stops itself. This **stands for** hardware that sees the backlog without a delay.
- **paced:** the writers send at a fixed rate.

## Results

L3 hits of the victim and write rate, compared with idle and with no control (4 writers, run 1):

| Control | Length of one stop | L3 hits | Write rate |
|---|---|---|---|
| none | - | 2% | 100% |
| monitor | 10 us | 2% | 99.8% |
| monitor | 30 us | 22% | 99% |
| monitor | 50 us | 47% | 72% |
| monitor | 100 us | 71% | 40% |
| **fast, at 64 writes** | 0.5-2 us | **100%** | **99.7%** |
| fast, at 64 writes | 4 us | 100% | 97% |
| fast, at 64 writes | 8 us | 100% | 50% |
| paced, 1.04 GB/s | - | 100% | 98.7% |

With 1 writer, the monitor does better: 68% of the L3 hits at 98% of the write rate (20 us stops).

## Reasoning

- **The protection costs almost nothing.** The bank is the limit in all cases. A writer that stops in time loses only the place of its writes in the queues, and not its bandwidth.
- **The length of a stop has a clear limit.** The bank needs 64 x 61 ns = 3.9 us for 64 waiting writes. A longer stop leaves the bank idle. The same rule holds for 32 writes (2 us) and 128 writes (8 us).
- **Software reacts too late.** The queues fill in less than 1 us ([test 18](../18-how-fast/README.md)), but the monitor looks only every 3-12 us. Between two looks, the writers fill all queues again.

## Limits

- "fast" is a model. The writer knows the speed of the bank and that no other core uses it. Real hardware must measure the backlog.
- The monitor reads the total WPQ level, because no known counter gives the level per bank. Here all writes go to one bank, so both are the same.
- We tested one flooded bank with random rows. We did not measure reads of other banks in the same pseudo-channel.

## Figures

| Figure | Shows |
|---|---|
| [victim-vs-cost.pdf](victim-vs-cost.pdf) | L3 hits of the victim against the write rate that is left, for each control |
| [cost-vs-pause.pdf](cost-vs-pause.pdf) | write rate that is left against the length of one stop |

## Files

`run.sh` builds and runs the test, then plots. `test.cpp` and `plot.py` are the test and its plots, and `../common/victim.h` has the writers and the victim. The results are in `logs/log.txt` and `logs/pause.csv`. `logs/run2/` is a second, identical run.
