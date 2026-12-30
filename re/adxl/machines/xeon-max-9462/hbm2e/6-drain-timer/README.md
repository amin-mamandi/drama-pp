# Is the drain timer tied to refresh?

**Answer:** no. Refresh and drains have similar periods, but writes do not wait for a refresh. The data fits an **age limit of about 4 us**: when the oldest write gets that old, the queue drains.

All tests share the setup in [common/README.md](../common/README.md).

## Methodology

**Refresh interval.** We measure it in two independent ways on an idle channel:

- the refresh counter, divided by the 32 banks
- single reads to one bank: a read that meets a refresh is slow, so the time between slow reads is the refresh interval

**Time in the queue.** Readers keep the read queue busy, and writes arrive from every 0.1 us to every 16 us. The average time in the queue is the average number of entries divided by the arrival rate (Little's law). For isolated writes, this value separates the possible causes:

| Cause of a timed drain | Expected average wait of an isolated write |
|---|---|
| Fixed clock or refresh, every T | T / 2, because writes arrive at random times |
| Age of the oldest write, limit T | T |

## Results

- **Refresh:** both methods show that the controller refreshes one bank every **3.90 us**. The counter shows the same value at every load.
- **Time in the queue:**

| Readers | Time with reads pending | Isolated writes (every 16 us) | Frequent writes (every 0.09 us) |
|---|---|---|---|
| 0 | 0% | 0.08 us | 0.04 us |
| 6 | 98.1% | 2.6 us | 1.8 us |
| 9 | 99.6% | 3.3 us | 1.9 us |
| 12 | 99.7% | **3.5 us** | **2.0 us** |

## Reasoning

- **HBM2e refreshes bank by bank.** A refresh of all banks at once would give a count 32 times lower.
- **Isolated writes wait 3.5 us, not 2 us.** A fixed clock or refresh with a period near 4 us would give about 2 us. An age limit gives a value close to the limit.
- **Frequent writes wait 2 us, half the limit.** The oldest write starts a drain, and all newer writes leave with it. Their ages are spread evenly from 0 to the limit.
- **The limit is about 4 us.** Isolated writes stay a little below it, because some leave early in a short gap between reads. With more reads pending, the wait gets longer (2.6, 3.3, 3.5 us).
- **This explains the 4.3 us** between drains in the watermark test: about 4 us of waiting, plus the drain and the next arrival.
- **Without reads, writes leave at once.** The timer matters only while reads are pending.

## Limits

- We do not see the limit directly. We see only averages. "About 4 us" is an estimate.
- It is close to the refresh interval of 3.90 us. The controller may use the same setting for both. The test only shows that the moment of a refresh does not start the drain.
- The refresh counter event is not documented for this CPU, but the latency method gives the same interval.

## Figures

| Figure | Shows |
|---|---|
| [refresh-interval.pdf](refresh-interval.pdf) | time between slow reads of one bank, and the interval from the refresh counter |
| [write-wait.pdf](write-wait.pdf) | average time that a write waits in the queue, against the time between writes |

## Files

| File | Content |
|---|---|
| `run.sh` | builds and runs this test, then plots |
| `test.cpp`, `plot.py` | the test and its plots |
| `logs/log.txt` | full output, with date and machine load |
| `logs/run2/` | data of a second, identical run |
| `logs/refresh-gaps.csv` | time between slow reads to one bank |
| `logs/residence.csv` | time in the queue for every load |
