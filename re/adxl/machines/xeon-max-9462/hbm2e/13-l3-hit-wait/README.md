# Where does an L3 hit wait when the WPQ is full?

**Answer:** it waits in the **ingress queue of the CHA, before the TOR**. An L3 hit stays about 12 ns in the TOR, whether the TOR is empty or full. All the extra latency (0.4 to 1.8 us) comes before that. The hit waits behind older requests, and a full TOR admits only one of them per 61 ns.

This continues [test 10](../10-core-to-wpq/README.md), which explains the CHA, the TOR and the ingress queue. The setup is in [common/README.md](../common/README.md).

## Methodology

- 0 to 4 threads flood one HBM bank. In the first part, they and the reader use only lines of one CHA. In the second part, all use lines of all ten CHAs.
- One core reads DDR5 lines that are in L3, one at a time. `cldemote` moves each line from L2 back to L3 after the read.
- **Time in the TOR** = TOR entries of L3-hit reads / number of such reads per second. Counters: `TOR_OCCUPANCY.IA_HIT_DRD` and `TOR_INSERTS.IA_HIT_DRD`.
- **Time before the TOR** = extra latency compared with no writers, minus the extra time in the TOR.
- **Expected wait** = requests ahead in the ingress queue x 61 ns, the time in which a full bank takes one write.
- **Foreign traffic:** L3 hits of other programs would also count. We measure in windows of 1.5 or 3 ms. We keep a window only if the CHAs count about as many hits as the reader made.

## Results

**Writers and reader on one CHA** (mean values, both runs):

| Writers | TOR | Ingress queue | L3 hit latency | In the TOR | Before the TOR | Expected wait |
|---|---|---|---|---|---|---|
| 0 | 0.3-0.4 | 0 | 38 ns | 12.4 ns | 0 | - |
| 1, WPQ not full (0.99 GB/s) | 1.6 | 0 | 38 ns | 12.4 ns | 0 | - |
| **1** | 25.8 | 7.5 | **450 ns** | **12.5 ns** | **412 ns** | 429 ns |
| 2 | 25.9 | 15.5 | 909-914 ns | 12.8 ns | 870-875 ns | 915 ns |
| 3 | 25.9 | 23.5 | 1365 ns | 12.6 ns | 1326 ns | 1401 ns |
| 4 | 25.9 | 30.8 | 1808-1813 ns | 12.5 ns | 1769-1775 ns | 1847 ns |

**All ten CHAs** (TOR and ingress: sum over the CHAs):

| Writers | TOR | Ingress queue | Mean latency | Median | Slowest 1% | In the TOR |
|---|---|---|---|---|---|---|
| 0 | 0.4 | 0 | 39 ns | 39 ns | 42 ns | 9.4 ns |
| 1 | 150-152 | 6.8 | 440-444 ns | 39 ns | 5.2 us | 10.5 ns |
| 2 | 166-170 | 13.9 | 882-887 ns | 39 ns | 8.2-8.6 us | 10.7 ns |
| 4 | 177-181 | 28-29 | 1633-1708 ns | 39 ns | 12-13 us | 11.3 ns |

## Reasoning

- **A hit needs a TOR entry.** The CHA counts one TOR insert per L3-hit read, although the read never goes to memory.
- **The full TOR does not slow the hit itself.** When the hit has an entry, the CHA serves it in 12 ns, next to 25 waiting writes.
- **The ingress queue is where it waits.** A TOR entry gets free only when the bank takes a write, every 61 ns. It goes to the head of the queue, not to the request that could finish fastest. This is head-of-line blocking. The number of requests ahead x 61 ns predicts the wait within 5-6%.
- **Both parts are needed.** The full TOR sets how fast the queue moves. The queue length sets how long the hit waits. Without a full TOR (0.99 GB/s), the wait is zero.
- **With all ten CHAs, the mean is almost the same, but the shape differs.** Most reads meet a CHA that has space and are normal. A few meet a full one and wait 5-13 us. The wait there is longer, because the CHAs share the bank, so each one gets a free entry less often.

## What this means

- A request that needs no memory still pays for the slowest bank in use.
- If the CHA let hits pass, they would wait for at most about one free entry. Reserved TOR entries alone would not help, because the hit would still be behind the writes in the same queue. This is reasoning, not a test.

## Limits

- The ingress counter (`0x11`) is not in Intel's list for this CPU. Its values fit the measured waits.
- The expected wait is 4-6% too high with 2 to 4 writers. We did not look for the reason.
- With all ten CHAs, up to about 20% of the counted hits come from other programs. This affects only the time in the TOR, not the latency.
- "Before the TOR" also includes any wait on the way to the CHA. With one CHA, the queue length explains all of it.
- We tested one reader with one read at a time, and HBM2e writers. The [DDR5 page](../../ddr5/13-l3-hit-wait/README.md) has the results for DDR5 writers.

## Figures

| Figure | Shows |
|---|---|
| [l3-hit-latency.pdf](l3-hit-latency.pdf) | mean latency of an L3 hit and its parts, with one CHA (left) and with all 10 CHAs (right) |

## Files

`run.sh`: builds and runs the test, then plots. `test.cpp`, `plot.py`: the test and its plots. `logs/log.txt`, `logs/hits.csv`: results. `logs/run2/`: a second, identical run.
