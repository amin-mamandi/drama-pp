# DDR5: can row hits starve a row miss?

**Answer:** not at the load we could create. Eight threads that read one open row delay a row miss in the same bank by about **60 ns** (mean latency, 132 to 192 ns). HBM2e adds about 75 ns.

This is the same test as on HBM2e: [method and code](../../hbm2e/4-row-hit-priority/README.md). The setup is in [ddr5/README.md](../README.md#controller-tests).

| 8 competing threads read | Mean probe latency | p99 |
|---|---|---|
| nothing (idle) | 132 ns | 246 ns |
| one open row, same bank | 192 ns | 343 ns |
| random rows, same bank | **862 ns** | 1064 ns |
| one open row, other bank | 147 ns | 327 ns |

- The probe also breaks the row hits: reads per activation fall from 13 to 7.
- The read queue held only about 4 reads, so a stronger row-hit stream could still behave differently.

## Figures

| Figure | Shows |
|---|---|
| [row-miss-latency.pdf](row-miss-latency.pdf) | latency of a row miss against the number of competing threads |
| [reads-per-activation.pdf](reads-per-activation.pdf) | reads served by one row activation, with and without row misses |

## Files

`./run.sh` repeats the test and the plots. The code and `plot.py` are in [hbm2e/4-row-hit-priority](../../hbm2e/4-row-hit-priority/README.md). The data is in `logs/latency.csv`, `logs/log.txt`. `logs/run2/` is a second run.
