# DDR5: when do writes get priority, and when does a drain start?

**Answer:** waiting writes change class at about **1.4, 1.6 and 2.0 us** (HBM2e: 1.9, 2.4 and 2.8 us). A drain starts by age about every 3.9 us, or when the queue reaches **23 of 40 entries** (HBM2e: 55 of 64). While reads are waiting, the controller then stays with reads for at least about **0.65 us** between two drains.

This is the same test as on HBM2e: [method and code](../../hbm2e/7-write-priority/README.md). The setup is in [ddr5/README.md](../README.md#controller-tests).

## Age classes

| Service time of the bank | Class changes at | Command priority rises at |
|---|---|---|
| 86 ns per write | 1.42, 1.64, 1.97 us | 1.75 us |
| 112 ns per write | 1.42, 1.63, 2.03 us | 1.75 us |
| 146 ns per write | 1.41, 1.61, 2.02 us | 1.81 us |

The limits stay the same while the service time changes, so they are ages and not queue levels.

## High mark: 23 entries

The test sends bursts of writes to one bank, without reads. The values are per burst:

| Writes in the burst | Reaches 23 entries | Level drains started |
|---|---|---|
| 22 | 0.00 | 0.00 |
| 23 | 0.06 | 0.06 |
| 24 | 0.53 | **0.50** |
| 25 | 1.16 | **1.00** |

## Shortest time between drains: 0.65 us

This table is for 12 readers and random banks (`../9-bank-isolation/logs/drains.csv`):

| Write rate (GB/s) | 0.95 | 1.08 | 1.24 | 1.44 | 1.73 | 2.04 | 2.47 |
|---|---|---|---|---|---|---|---|
| Time outside of drains, per drain (us) | 0.73 | 0.67 | 0.65 | 0.65 | 0.65 | 0.65 | 0.65 |

- The time stays at 0.65 us while the write rate doubles. The simplest explanation is a minimum time for reads after each drain.
- During that time the queue can grow past 23. At 2 GB/s it often reaches 38 of 40 entries.
- HBM2e shows no such constant: its time keeps falling, to 0.71 us at 2.5 GB/s. It may have a limit that this load does not reach.

## Limits

- The counters are not documented. The high mark comes from bursts to one bank.
- The minimum read time is an inference from averages, not a trace of single drains.
- The low mark is only a rough estimate, 16-20 entries, from `../logs/wpq-watermark.csv`.

## Figures

| Figure | Shows |
|---|---|
| [age-classes.pdf](age-classes.pdf) | writes that leave in each age class, against the burst size |
| [age-limits.pdf](age-limits.pdf) | age at which a write changes its class, for three service times |
| [drain-causes.pdf](drain-causes.pdf) | drains per us that start because of age and because of the queue level |

## Files

`./run.sh` repeats the test and the plots. The code and `plot.py` are in [hbm2e/7-write-priority](../../hbm2e/7-write-priority/README.md). The data is in `logs/bursts.csv`, `logs/high-mark.csv`, `logs/rates.csv`, `logs/scan.csv`, `logs/scan-pch1.csv`, `logs/log.txt`. `logs/run2/` is a second run (without the scans).
