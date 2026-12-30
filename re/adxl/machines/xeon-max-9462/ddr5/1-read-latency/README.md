# DDR5: do writes delay reads?

**Answer:** yes. Writes delay mostly the slowest reads, as on HBM2e. They also delay reads on the other sub-channel, but not on another channel.

This is the same test as on HBM2e: [method and code](../../hbm2e/1-read-latency/README.md). The setup is in [ddr5/README.md](../README.md#controller-tests).

| Probe reads go to | p99, reads only | p99, with 2.0 GB/s writes |
|---|---|---|
| same sub-channel | 847 ns | **1254 ns** |
| other sub-channel, same channel | 445 ns | **575 ns** |
| other channel | 270 ns | 274 ns |

- The mean on the same sub-channel rises from 379 to 484 ns.
- Idle DDR5 reads have a median of 107 ns.

## Figures

| Figure | Shows |
|---|---|
| [p99-vs-write-rate.pdf](p99-vs-write-rate.pdf) | 99th-percentile read latency against the write rate, for reads to the same pseudo-channel, the other pseudo-channel and another channel |
| [latency-distribution.pdf](latency-distribution.pdf) | share of reads slower than a given latency, for four loads |
| [latency-over-time.pdf](latency-over-time.pdf) | latency of single reads during 40 us, with reads and 1.0 GB/s of writes |

## Files

`./run.sh` repeats the test and the plots. The code and `plot.py` are in [hbm2e/1-read-latency](../../hbm2e/1-read-latency/README.md). The data is in `logs/summary.csv`, `logs/distribution.csv`, `logs/trace.csv`, `logs/log.txt`. `logs/run2/` is a second run.
