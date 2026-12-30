# Which core is the cause: the one with the highest bandwidth?

**Answer:** no. Four cores that each move **17 GB/s** do not hurt the victim. One core that writes **1.05 GB/s** to one bank takes 96% of its L3 hits, and reduces the four fast cores to 0.15 GB/s each. Only a stop of that one core helps. The cause can also be 8 cores with only **0.13 GB/s** each.

This continues [test 10](../10-core-to-wpq/README.md), which explains the CHA, the TOR and the ingress queue. The setup is in [common/README.md](../common/README.md). The "victim" is one core that reads L3 hits or DDR5. It does not use the flooded bank.

## Methodology

- **Part 1:** four "streamers" copy large buffers on the same HBM2e node, over all channels and banks. The "cause" floods one bank. We stop or slow one of them at a time. Each thread counts its own bytes.
- **Part 2:** 1, 2, 4 or 8 threads write to one bank. Together they send 0.6 to 2 GB/s.

## Results

**Part 1** (run 1, the victim has 454 reads/us when idle):

| Case | Cause (GB/s) | Each streamer (GB/s) | L3 hits of the victim |
|---|---|---|---|
| 4 streamers | - | 17.3 | 454 |
| **4 streamers and the cause** | 1.05 | **0.15** | **16** |
| stop one streamer | 1.05 | 0.16 | 16 |
| stop all streamers | 1.05 | - | 16 |
| **stop the cause** | - | 17.3 | **454** |
| slow the cause to 1.0 GB/s | 1.00 | 3.0 | 442 |
| slow the cause to 0.9 GB/s | 0.90 | 9.7 | 455 |
| **slow the cause to 0.8 GB/s** | 0.80 | **16.8** | **454** |

**Part 2,** L3 hits of the victim (run 1):

| All writers together | 1 writer | 2 writers | 4 writers | 8 writers |
|---|---|---|---|---|
| 1.00 GB/s | 454 | 455 | 454 | 455 |
| 1.05 GB/s | 454 | 454 | 454 | 454 |
| **1.10 GB/s** | 203 | 96 | 83 | 86 |
| 1.50 GB/s | 26 | 22 | 18 | 15 |

## Reasoning

- **Bandwidth points to the wrong core at the start.** Before the harm, each streamer has 16 times the bandwidth of the cause.
- **It is also ambiguous later.** During the harm, the cause has the highest bandwidth (1.05 against 0.15 GB/s), because it slowed all others. But 1.05 GB/s is a normal value for a harmless core.
- **A limit per core does not work.** Eight writers with 0.13 GB/s each do the same harm. What counts is the sum of all writes to one bank.
- **The limit is sharp.** An offered rate 5% above the maximum of the bank removes 55-82% of the L3 hits.
- **Normal traffic uses the bank too.** With the streamers, the cause must go down to 0.8 GB/s before they recover, because they also write to this bank.

**Consequence for a control mechanism:** count the requests per core **and** per bank, and compare each core with its share of the bank.

## Limits

- The streamers copy memory in order. We did not test real programs.
- We did not test a control that uses bandwidth, such as Intel MBA. It needs root.

## Figures

| Figure | Shows |
|---|---|
| [victim-by-case.pdf](victim-by-case.pdf) | L3 hits of the victim, when different cores stop |
| [bandwidth-by-case.pdf](bandwidth-by-case.pdf) | bandwidth of the streamers and of the cause, for the same cases |
| [small-writers.pdf](small-writers.pdf) | L3 hits of the victim against the total write rate, for 1 to 8 writers |

## Files

`run.sh` builds and runs the test, then plots. `test.cpp` and `plot.py` are the test and its plots, and `../common/victim.h` has the writers and the victim. The results are in `logs/log.txt` and `logs/cores.csv`, `logs/small-writers.csv`. `logs/run2/` is a second, identical run.
