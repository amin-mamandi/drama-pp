# DDR5: do writes delay reads?

**Answer:** yes, mostly the slowest reads, as on HBM2e. The other sub-channel is also affected. Another channel is not.

Same test as on HBM2e: [method and code](../../hbm2e/1-read-latency/README.md). Setup: [ddr5/README.md](../README.md#controller-tests).

| Probe reads go to | p99, reads only | p99, with 2.0 GB/s writes |
|---|---|---|
| same sub-channel | 847 ns | **1254 ns** |
| other sub-channel, same channel | 445 ns | **575 ns** |
| other channel | 270 ns | 274 ns |

- The mean on the same sub-channel rises from 379 to 484 ns.
- Idle DDR5 reads have a median of 107 ns.

Data: `summary.csv`, `distribution.csv`, `trace.csv`, `plot.pdf`, `log.txt`. `run2/` is a second run.
