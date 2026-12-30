# How fast does the harm start, and how long does it last?

**Answer:** when all requests use one CHA, the first L3 hits are slow **0.4 us** after the start of a burst. With all ten CHAs, it takes about 1.1 us. The harm then lasts until the bank has written the burst: **57 us for 1024 writes**. Bursts of up to about 100 writes (one CHA) or 256 writes (all CHAs) do almost no harm.

This continues [test 10](../10-core-to-wpq/README.md), which explains the CHA, the TOR and the ingress queue. The setup is in [common/README.md](../common/README.md). The "victim" is one core that reads L3 hits or DDR5. It does not use the flooded bank.

## Methodology

- **Part 1:** one core sends a burst of 32 to 1024 writes to one bank every 100 us. Another core reads L3 hits, one at a time. We sort the reads by the time since the start of the burst. "Slow" means more than twice the idle latency.
- **Part 2:** one writer sends bursts of 16 to 2048 writes, with the same average rate for all burst sizes.

## Results

**Part 1** (both runs):

| Writes in the burst | One CHA: first slow hit | One CHA: last slow hit | All CHAs: first slow hit | All CHAs: last slow hit |
|---|---|---|---|---|
| up to 96 | none | none | none | none |
| 128 | 0.4 us | 2.4-2.5 us | none | none |
| 256 | 0.4 us | 10 us | none | none |
| 512 | 0.4 us | 26 us | 1.1 us | 18-19 us |
| 1024 | 0.4 us | 57 us | 1.1 us | 50-51 us |

**Part 2,** L3 hits of the victim compared with idle (all CHAs, run 1):

| Average write rate | Bursts of up to 192 | 256 | 512 | 1024 | 2048 |
|---|---|---|---|---|---|
| 1.0 GB/s | 100% | 99% | 52% | 27% | 18% |
| 0.5 GB/s | 100% | 100% | 76% | 64% | 59% |
| 0.25 GB/s | 100% | 100% | 88% | 82% | 79% |

## Reasoning

- **The free space in the queues decides.** With one CHA, the WPQ (64) and one TOR (26) hold 90 writes. With ten CHAs, they hold up to 64 + 260 = 324. Larger bursts reach the ingress queues.
- **The end is easy to predict.** The bank writes all but about 90 writes before the L3 hits are fast again. (1024 - 90) x 61 ns = 57 us, and (512 - 90) x 61 ns = 26 us.
- **An average rate hides the harm.** A rate of 0.25 GB/s is a quarter of what the bank can take. With large bursts, it still removes 12-21% of the L3 hits.

**Consequence for a control mechanism:** it must react within about 0.4-1 us. A counter of bandwidth over a longer time sees nothing.

## Limits

- One writer and one burst size at a time. More writers can fill the queues faster.
- The first slow hit has a resolution of 0.05 us.

## Figures

| Figure | Shows |
|---|---|
| [latency-after-burst.pdf](latency-after-burst.pdf) | median latency of an L3 hit against the time since the start of the burst (one CHA) |
| [same-average-rate.pdf](same-average-rate.pdf) | L3 hits of the victim against the burst size, for three average rates |

## Files

`run.sh` builds and runs the test, then plots. `test.cpp` and `plot.py` are the test and its plots, and `../common/victim.h` has the writers and the victim. The results are in `logs/log.txt` and `logs/timeline.csv`, `logs/delay.csv`, `logs/same-rate.csv`. `logs/run2/` is a second, identical run.
