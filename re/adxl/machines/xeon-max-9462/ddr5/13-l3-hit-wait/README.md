# DDR5: where does an L3 hit wait when the WPQ is full?

**Answer:** it waits in the **ingress queue of the CHA**, as on HBM2e. It stays only about 12.5 ns in the TOR. The wait before the TOR is **0.6 to 2.8 us**. It is longer than on HBM2e (0.4 to 1.8 us), because one DDR5 bank takes a write only every 91.5 ns.

This is the same test as on HBM2e: [method and code](../../hbm2e/13-l3-hit-wait/README.md). The setup is in [ddr5/README.md](../README.md#controller-tests).

**Writers and reader on one CHA** (mean values, both runs):

| Writers | Ingress queue | L3 hit latency | In the TOR | Before the TOR | Expected: requests ahead x 91.5 ns |
|---|---|---|---|---|---|
| 0 | 0 | 38 ns | 12.4 ns | 0 | - |
| 1, WPQ not full (0.66 GB/s) | 0 | 38 ns | 12.4 ns | 0 | - |
| **1** | 7.6-7.7 | **675-681 ns** | **12.4-12.7 ns** | **636-643 ns** | 657-660 ns |
| 2 | 15.6-15.7 | 1346-1396 ns | 12.7 ns | 1308-1357 ns | 1385-1392 ns |
| 3 | 23.6 | 1976-2136 ns | 12.5-12.7 ns | 1938-2097 ns | 2116 ns |
| 4 | 30.8 | 2602-2876 ns | 12.6 ns | 2563-2837 ns | 2772-2773 ns |

**All ten CHAs:**

| Writers | Mean latency | Median | Slowest 1% |
|---|---|---|---|
| 0 | 38-39 ns | 39 ns | 41 ns |
| 1 | 649-662 ns | 39 ns | 7.5-7.8 us |
| 2 | 1180-1192 ns | 39 ns | 12.5-13.9 us |
| 4 | 2042-2192 ns | 39 ns | 18-20 us |

- **The simple model holds on both memories.** The wait is the number of requests ahead x the time of one write in the bank. It fits within 9% here.
- **The bank speed sets the damage.** The queues have the same length as on HBM2e. The DDR5 bank is 1.5 times slower, and the wait is about 1.5 times longer.

The limits of the [HBM2e test](../../hbm2e/13-l3-hit-wait/README.md) also apply here. With all ten CHAs, up to 25% of the counted hits come from other programs. This affects only the time in the TOR.

## Figures

| Figure | Shows |
|---|---|
| [l3-hit-latency.pdf](l3-hit-latency.pdf) | mean latency of an L3 hit and its parts, with one CHA (left) and with all 10 CHAs (right) |

## Files

`./run.sh` repeats the test and the plots. The code and `plot.py` are in [hbm2e/13-l3-hit-wait](../../hbm2e/13-l3-hit-wait/README.md). The data is in `logs/hits.csv` and `logs/log.txt`. `logs/run2/` is a second run.
