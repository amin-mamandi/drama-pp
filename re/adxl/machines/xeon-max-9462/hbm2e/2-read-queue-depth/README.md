# How many reads can wait in the read queue?

**Answer:** the read pending queue (RPQ) of one pseudo-channel never held more than **35 reads**. All banks share this limit.

All tests share the setup in [common/README.md](../common/README.md).

## Methodology

- 1 to 15 readers send row-miss reads to 1, 2, 4, 8 or 32 banks of one pseudo-channel. Fewer banks serve reads more slowly, so the queue fills more.
- The occupancy counter gives the share of cycles with at least N reads in the queue, for N up to 80.

## Results

With 15 readers:

| Banks | Read rate (GB/s) | Average entries | Highest level seen |
|---|---|---|---|
| 1 | 1.35 | 33.7 | **35** |
| 2 | 2.54 | 32.4 | 35 |
| 4 | 4.82 | 30.0 | 34 |
| 8 | 8.72 | 25.8 | 34 |
| 32 | 15.11 | 15.6 | 27 |

With one bank, at least 33 entries are in use 99% of the time, 35 entries 0.7% of the time, and 36 never.

## Reasoning

- **35 is a hard limit.** The top level is the same with 2, 4, 8 and 15 readers. If the readers were the limit, more of them would raise it.
- **The limit is shared, not per bank.** Two banks also stop at 35. Separate limits would allow up to 70.
- **One bank can fill the read queue,** as it can fill the write queue. Reads of other programs then wait outside the controller.
- With 32 banks, reads finish too fast to fill the queue.

## Limits

The counter shows how many reads the queue admits. The hardware queue could be larger. A flow-control limit in front of it could then set the value of 35. For comparison, the write queue holds 64 entries.

## Figures

| Figure | Shows |
|---|---|
| [queue-level.pdf](queue-level.pdf) | share of time with at least N reads in the queue, by number of banks |
| [highest-level.pdf](highest-level.pdf) | highest queue level against the number of reader threads |

## Files

| File | Content |
|---|---|
| `run.sh` | builds and runs this test, then plots |
| `test.cpp`, `plot.py` | the test and its plots |
| `logs/log.txt` | full output, with date and machine load |
| `logs/run2/` | data of a second, identical run |
| `logs/levels.csv` | share of cycles for every level and case |
