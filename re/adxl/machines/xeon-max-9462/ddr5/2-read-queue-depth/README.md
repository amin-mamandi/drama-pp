# DDR5: how many reads can wait?

**Answer:** at most **35** reads can wait per sub-channel. All banks share this limit. It is the same as on HBM2e.

This is the same test as on HBM2e: [method and code](../../hbm2e/2-read-queue-depth/README.md). The setup is in [ddr5/README.md](../README.md#controller-tests).

- With 1 to 32 banks and enough readers, the counter reaches 35 entries and never 36.
- One bank alone can fill the queue: with 4 or more readers it holds 35 reads for 69-76% of the time. Reads to other banks must then wait outside of the queue.

## Figures

| Figure | Shows |
|---|---|
| [queue-level.pdf](queue-level.pdf) | share of time with at least N reads in the queue, by number of banks |
| [highest-level.pdf](highest-level.pdf) | highest queue level against the number of reader threads |

## Files

`./run.sh` repeats the test and the plots. The code and `plot.py` are in [hbm2e/2-read-queue-depth](../../hbm2e/2-read-queue-depth/README.md). The data is in `logs/levels.csv`, `logs/log.txt`. `logs/run2/` is a second run.
