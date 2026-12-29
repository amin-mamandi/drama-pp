# DDR5: can row hits starve a row miss?

**Answer:** not at the load we could create. Eight threads that read one open row add about **60 ns** to the mean latency of a row miss in the same bank (132 to 192 ns). HBM2e adds about 75 ns.

Same test as on HBM2e: [method and code](../../hbm2e/4-row-hit-priority/README.md). Setup: [ddr5/README.md](../README.md#controller-tests).

| 8 competing threads read | Mean probe latency | p99 |
|---|---|---|
| nothing (idle) | 132 ns | 246 ns |
| one open row, same bank | 192 ns | 343 ns |
| random rows, same bank | **862 ns** | 1064 ns |
| one open row, other bank | 147 ns | 327 ns |

- The probe also breaks the row hits: reads per activation fall from 13 to 7.
- The read queue held only about 4 reads, so a stronger row-hit stream could still behave differently.

Data: `latency.csv`, `plot.pdf`, `log.txt`. `run2/` is a second run.
