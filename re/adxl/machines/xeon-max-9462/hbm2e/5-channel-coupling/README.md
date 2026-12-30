# Do the two pseudo-channels drain together?

**Answer:** yes. When pseudo-channel A drains often, its neighbor B drains about 3 times more often too, although B's own load does not change.

The setup shared by all tests is in [common/README.md](../common/README.md).

## Methodology

- Pseudo-channel B gets 6 readers and slow writes, so it drains on its timer.
- Pseudo-channel A, in the same channel, gets no load, only reads, reads with slow writes, or reads with fast writes (2 GB/s). Fast writes make A drain by queue level, about every 0.45 us.
- **Control:** the fast load goes to another channel instead of A.
- The time between drains is the time between rises of B's queue through level 4.

## Results

| Extra load | Time between drains of B (us) | | Average entries in B | |
|---|---|---|---|---|
| | B writes 0.43 GB/s | 0.69 GB/s | 0.43 GB/s | 0.69 GB/s |
| None | 2.5 | 2.9 | 9.8 | 16.3 |
| A: reads | 2.7 | 2.9 | 10.2 | 16.9 |
| A: reads, slow writes | 2.7 | 3.1 | 10.1 | 16.9 |
| **A: reads, fast writes** | **0.9** | **1.0** | **4.2** | **7.6** |
| Control: other channel | 2.4 | 2.9 | 9.7 | 16.2 |

## Reasoning

- **A's drains also empty B.** Only A's load changed, and B's queue became less than half as full.
- **It is not a general load effect.** The same load on another channel changes nothing. Reads on A change nothing either.
- **Possible reason:** both pseudo-channels share one command bus and one scheduler. If one must switch to writes, it can be cheaper to let the other write at the same time. This is an explanation, not something the test proves.
- B drains at about half the rate of A. B may skip some drains, or have too few entries for the counter to see them.
- **Consequence:** a program with many writes on one pseudo-channel also delays reads on the other. Test 1 measures this.

## Limits

- Reads were pending in B for 95% of the time, not 99%, because only 6 CPUs were free per side. B therefore drains more often than the timer alone would require (2.5-3 us instead of about 4 us).
- The counters show rates, not the exact moments. They do not show whether both drains start at the same instant.

## Figures

| Figure | Shows |
|---|---|
| [queue-level.pdf](queue-level.pdf) | write queue level of pseudo-channel B, for five loads elsewhere |
| [load-comparison.pdf](load-comparison.pdf) | time between drains of B, for the same loads |

## Files

| File | Content |
|---|---|
| `run.sh` | builds and runs this test, then plots |
| `test.cpp`, `plot.py` | the test and its plots |
| `logs/log.txt` | full output, with date and machine load |
| `logs/run2/` | data of a second, identical run |
| `logs/levels.csv` | share of cycles and rises for every level, for A and B |
