# When does a waiting write get a higher priority?

**Answer:** the controller sorts waiting writes into four classes by **age**. The class rises at about **1.9, 2.4 and 2.8 us**. At about **4 us**, the oldest write forces a drain. Independently, a drain starts when the queue reaches **55 of 64 entries**.

All tests share the setup in [common/README.md](../common/README.md).

## The counters

These events are **not in Intel's event list** for this CPU. `scan.cpp` found them by counting all event codes under six loads. The meanings are our reading of the data. The codes are for pseudo-channel 0. The codes for pseudo-channel 1 are in [8-hidden-counters](../8-hidden-counters/README.md).

| Event | Umask | Our reading | Evidence |
|---|---|---|---|
| `0x14` | `1`, `2`, `4`, `8` | writes that leave the queue in age class 1, 2, 3, 4 | the sum of the four is all writes |
| `0x27` | `1`, `2`, `4` | write commands by priority class (two commands per write) | their sum is all write commands. Class 2 begins exactly with age class 4 |
| `0x26` | `1`, `2`, `4` | the same for read commands | their sum is all read commands |
| `0x07` | `1`, `4`, `8` | commands in normal mode, level-triggered drain, age-triggered drain | their sum is all commands |
| `0x50` | `1`, `2` | drains started by age, by queue level | rates match the drain periods of earlier tests |
| `0x52` | `2` | cycles in a forced drain | nonzero only with forced drains |

Intel documents one kind of priority: requests that the CPU's cache agent (CHA) marks as `ISOCH`. Those counters stayed at **zero** for our reads and writes. The memory controller therefore sets the priority that we see here.

## Methodology

- **Known waiting times.** One core sends a burst of writes to different rows of one bank. The bank serves one write after the other, so write number k waits k times the service time. The service time comes from the occupancy counter.
- **Age or position?** One or two extra cores read from the same bank. The service time grows from 54 to 70 and 100 ns per write. If the class depends on age, the limits stay the same in us. If it depends on the position in the queue, they stay the same in entries.
- **High mark.** For bursts of 54 to 68 writes, compare the number of level-triggered drains with how often the queue reaches each level.
- **Normal load.** One thread writes at a set rate, with 0, 6 or 12 readers.

## Results

**Age limits** (the values are from run 1, and run 2 is within 0.02 us):

| Service time (ns per write) | Class 1 to 2 (us) | 2 to 3 (us) | 3 to 4 (us) | Command priority rises (us) |
|---|---|---|---|---|
| 55 | 1.92 | 2.37 | 2.82 | 2.79 |
| 70 | 1.91 | 2.37 | 2.84 | 2.78 |
| 100 | 1.87 | 2.31 | 2.76 | 2.65 |

**High mark:** drains per burst, and how many bursts reach a level:

| Burst size | Level-triggered drains | Reach 54 | Reach 55 | Reach 56 |
|---|---|---|---|---|
| 58 | 0.08 | 0.11 | **0.08** | 0.05 |
| 59 | 0.11 | 0.24 | **0.11** | 0.08 |
| 60 | 0.20 | 1.05 | **0.21** | 0.11 |
| 61 | 0.99 | 1.05 | **1.04** | 0.17 |

**What starts drains, with 12 readers:**

| Write rate (GB/s) | Drains by age (per us) | Drains by level (per us) |
|---|---|---|
| 0.22 | 0.22 | 0 |
| 0.96 | 0.21 | 0.00 |
| 1.08 | 0.05 | 0.29 |
| 2.03 | 0.00 | 0.98 |

## Reasoning

- **The class depends on age.** The service time almost doubles, but the limits in us move by at most 0.06. In entries, they shrink from 35 to 19.
- **It does not depend on how full the queue is.** With 12 readers, a single write in a nearly empty queue mostly leaves in class 4, because it waits long. With no readers, every write leaves in class 1.
- **The priority of the commands changes at the last limit,** about 2.8 us. Classes 2 and 3 are steps on the way. Their own effect is not visible in our data.
- **The forced drain comes later, at about 4 us.** With two readers on the bank, drains by age first appear in bursts whose last write waits about 4.0 us. This agrees with test 6.
- **The high mark is 55 entries.** Drains by level happen exactly as often as the queue reaches 55. The earlier estimate of 58 came from the overshoot: writes keep arriving when a drain starts.
- **Only one cause is active at a time.** Below about 1 GB/s of writes, the oldest write reaches 4 us before the queue reaches 55. Above that, the queue fills first.

## Limits

- We infer the meaning of the events. The sums and the controlled waiting times support it, but Intel does not confirm it.
- Command class 3 (`0x27`, umask `4`) appears only when many reads compete, about 1-2 writes per drain. We do not know its rule.
- Reads also have priority classes. We did not measure their age limits.
- The low mark is still not a sharp value. A level-triggered drain serves about 20 writes at 2 GB/s with 12 readers.

## Figures

| Figure | Shows |
|---|---|
| [age-classes.pdf](age-classes.pdf) | writes that leave in each age class, against the burst size |
| [age-limits.pdf](age-limits.pdf) | age at which a write changes its class, for three service times |
| [drain-causes.pdf](drain-causes.pdf) | drains per us that start because of age and because of the queue level |

## Files

| File | Content |
|---|---|
| `run.sh` | builds and runs this test, then plots |
| `test.cpp`, `plot.py` | the test and its plots. `plot.py` also prints the age limits |
| `scan.cpp`, `logs/scan.csv`, `logs/scan-pch1.csv` | search for the events, and all events that counted, with the load on pseudo-channel 0 or 1 |
| `logs/log.txt` | full output, with date and machine load |
| `logs/bursts.csv`, `logs/high-mark.csv`, `logs/rates.csv` | data of the three parts |
| `logs/run2/` | data of a second, identical run |
