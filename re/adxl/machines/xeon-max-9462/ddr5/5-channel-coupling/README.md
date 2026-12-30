# DDR5: do the two sub-channels drain together?

**Answer:** yes, they drain together, as on HBM2e.

This is the same test as on HBM2e: [method and code](../../hbm2e/5-channel-coupling/README.md). The setup is in [ddr5/README.md](../README.md#controller-tests).

Sub-channel B always gets reads and slow writes. The table gives the average number of entries in its write queue:

| Load on sub-channel A | B gets 0.43 GB/s writes | B gets 0.69 GB/s writes |
|---|---|---|
| none | 11.1 | 17.9 |
| reads | 11.1 | 18.0 |
| reads and slow writes | 11.1 | 17.9 |
| reads and **fast writes** | **3.2** | **5.2** |
| control: fast writes on another channel | 11.2 | 17.9 |

- Fast writes on A empty B's queue early, although B's own load is the same. So a drain on A also drains B.
- The hidden counters agree: drain starts are equal on both sub-channels, even if only one gets writes.
- The log also has a column "B period". It is not a drain period on DDR5, because the queue does not empty between drains.

## Figures

| Figure | Shows |
|---|---|
| [queue-level.pdf](queue-level.pdf) | write queue level of pseudo-channel B, for five loads elsewhere |
| [load-comparison.pdf](load-comparison.pdf) | average queue level of B, for the same loads |

## Files

`./run.sh` repeats the test and the plots. The code and `plot.py` are in [hbm2e/5-channel-coupling](../../hbm2e/5-channel-coupling/README.md). The data is in `logs/levels.csv`, `logs/log.txt`. `logs/run2/` is a second run.
