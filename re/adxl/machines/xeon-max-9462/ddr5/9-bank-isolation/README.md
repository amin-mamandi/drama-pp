# DDR5: which banks lose reads when another program writes?

**Answer:** all tested banks lose reads, as on HBM2e. One thread that writes **0.69 GB/s to a single bank** leaves the other banks only **25%** of their read bandwidth, even in another DIMM.

This is the same test as on HBM2e: [method and code](../../hbm2e/9-bank-isolation/README.md). The setup is in [ddr5/README.md](../README.md#controller-tests).

The table gives the read bandwidth left in banks 0-7:

| Writes go to | Write rate | Banks 0-7 |
|---|---|---|
| 24 other banks | 0.95 GB/s | 93% |
| one other bank (in the other DIMM) | 0.43 GB/s | 98% |
| one other bank | 0.66 GB/s | **58%** |
| one other bank | 0.69 GB/s | **25%** |
| bank 0 | 0.68 GB/s | bank 0: **1%**, banks 1-7: 26% |

- **Cause:** all banks share the write queue. One bank accepts at most about 0.7 GB/s, so its writes fill the queue. The controller then spends 58% (0.66 GB/s) to 88% (0.69 GB/s) of the time in drains.
- **There is a sharp limit.** Below 0.43 GB/s, the other banks lose 2-4%. The loss starts between 0.43 and 0.66 GB/s, close to the maximum of one bank.
- **During a drain**, reads get 1.3 GB/s instead of 12.4 GB/s (at 2.0 GB/s of writes to random banks).

**Consequence:** bank partitioning does not isolate programs on DDR5 either, not even with a separate DIMM of the same channel.

## Figures

| Figure | Shows |
|---|---|
| [read-bandwidth-left.pdf](read-bandwidth-left.pdf) | read bandwidth that is left, against the write rate of one thread |
| [bandwidth-in-drains.pdf](bandwidth-in-drains.pdf) | read and write bandwidth during drains and outside of them |
| [share-in-drains.pdf](share-in-drains.pdf) | share of all writes, and of all time, in drains |

## Files

`./run.sh` repeats the test and the plots. The code and `plot.py` are in [hbm2e/9-bank-isolation](../../hbm2e/9-bank-isolation/README.md). The data is in `logs/banks.csv`, `logs/drains.csv`, `logs/log.txt`. `logs/run2/` is a second run.
