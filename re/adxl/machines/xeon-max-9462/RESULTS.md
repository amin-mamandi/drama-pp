# DDR5 and HBM2e on the Xeon Max 9462: results and reasoning

## Summary

| | DDR5 (node 2) | HBM2e (node 4) |
|---|---|---|
| Physical banks, from the BIOS | 512 | 512 |
| Banks that timing can separate | **256** | **512** |
| Two banks that differ only in the upper bank bit | act as **one** (1.05x) | act as **two** (1.98x) |
| Write pending queue (WPQ) per pseudo-channel | **40 entries** | **64 entries** |
| Write drain marks: high / low | **23** / roughly 16-20 entries | **55** / about 45 entries |
| Page policy | open page, **adaptive** idle timer | open page, **fixed** idle timer (80-110 ns) |
| Refresh of one bank | every 1.95 us | every 3.90 us |
| Row size | 8 KiB | 1 KiB |

- On DDR5, banks work in pairs. Two banks that differ only in bank address bit BA1 share the throughput of one bank.
- HBM2e on the same CPU does not do this.
- The WPQ size does not cause the pairing. The most likely cause is bank tracking in the DDR5 memory controller. This is a hypothesis, because Intel does not document it.

A *pseudo-channel* here is the smallest unit with its own data bus: a 32-bit sub-channel on DDR5, and a 64-bit pseudo-channel on HBM2e.

## 1. How many banks are there?

**Method.** We use two independent sources:

- **BIOS:** `adxl_check.py` asks the BIOS for the DRAM location of 20,000 random addresses per node.
- **Timing:** `measure` alternates between two addresses. If they are in different rows of the same bank, each access must close one row and open the other. This is slow.

**Result.** On HBM2e, both give the same 9 address functions, so 512 banks. On DDR5, the BIOS gives 9 functions and timing gives 8. The missing function is `23 ^ 33`, which the BIOS reports as BA1.

| | DDR5 | HBM2e |
|---|---|---|
| Structure | 2 channels x 2 sub-channels x 2 DIMMs x 2 ranks x 32 banks | 4 controllers x 2 channels x 2 pseudo-channels x 2 stack IDs x 16 banks |
| Banks per pseudo-channel | 128 | 32 |

**Reasoning.** The BIOS count matches the DIMM specification, so the 512 DDR5 banks are real. Timing measures behavior. It puts two banks in one group if they delay each other like a single bank.

## 2. Do paired banks share bandwidth?

**Method.** `pair_bw` writes to many rows of one bank, then to two banks in turn. Every write opens a new row, so the bank itself is the limit. Two independent banks should give about 2x. The test covers all 256 pairs that differ only in the upper bank bit: BA1 (bit 23) on DDR5, and bit 17 on HBM2e.

**Result.** The table gives the median over 256 pairs, with the range in brackets:

| Bandwidth compared with one bank | DDR5 | HBM2e |
|---|---|---|
| One bank alone | 0.70 GB/s | 1.05 GB/s |
| Control: same bank, more rows | 0.99x | 1.00x |
| **Upper bank bit differs** | **1.05x** (1.04-1.06) | **1.98x** (1.97-2.00) |
| Control: other rank (DDR5) or bank group (HBM2e) | 1.96x | 1.98x |
| Control: other DIMM (DDR5) or stack ID (HBM2e) | 1.34x | 1.99x |

**Reasoning.**

- The controls behave as expected on the same data bus and the same core. Neither of them limits the DDR5 pairs.
- The pairing is therefore specific to BA1.
- The other-DIMM control reaches only 1.34x. Switching the bus between DIMMs costs time, which probably explains it. We did not test this further.

A separate two-thread test on DDR5 (`bank_bw`, not in this directory) shows two things. Reads behave the same way as writes. The other bank bit, BA0, does not pair banks:

| DDR5, two threads | Reads | Writes |
|---|---|---|
| BA1 partner | 1.13x | 1.06x |
| BA0 partner | 2.05x | 1.88x |

## 3. How deep is the write pending queue?

**Method.** `wpq_depth` floods one bank from one core. Each write needs a new row, so the bank drains slowly and the queue fills. The memory controller has a counter for the number of WPQ entries in use. With a threshold N, it counts the cycles in which at least N entries are in use. The largest N that ever occurs is the depth.

**Result.** The table gives the share of cycles with at least N entries in use:

| DDR5 | Run 1 | Run 2 | | HBM2e | Run 1 | Run 2 |
|---|---|---|---|---|---|---|
| 38 | 99.4% | 99.3% | | 62 | 99.4% | 99.3% |
| 39 | 84.3% | 83.8% | | 63 | 76.1% | 76.2% |
| **40** | **2.5%** | **6.5%** | | **64** | **2.4%** | **4.1%** |
| **41** | **0%** | **0%** | | **65** | **0%** | **0%** |

**Reasoning.**

- The queue is nearly full all the time, but never passes 40 or 64. A sharp stop at the same value in every run is a hardware limit, not a lack of load.
- Traffic from other programs can add entries. It cannot raise the limit.
- Timing alone does not show the depth. Other buffers sit in front of the WPQ. They absorb a burst of writes until about 300 lines on DDR5 and 400 on HBM2e. These two numbers are rough.

**Consequence.** One core that writes to one bank keeps the queue of the whole pseudo-channel nearly full. It writes about 0.7 GB/s on DDR5, or 1.05 GB/s on HBM2e. At those rates, a full queue takes about 3.7 us (DDR5) or 3.9 us (HBM2e) to drain.

## 4. When does the HBM2e queue drain?

A controller that prefers reads lets writes wait in the WPQ. It starts to drain at a *high mark* and returns to reads at a *low mark*. Intel does not document these marks, and their events are not in Intel's list.

**Method.** `wpq_watermark` keeps reads pending on one pseudo-channel for more than 99% of the time. It adds writes at a controlled rate. For every level N, it counts two things: the share of cycles with at least N entries, and how often the queue rises to N. All accesses go to random rows of 32 banks.

**Result.** There are two ways to drain (plots: [queue level](hbm2e/wpq-watermark-queue-level.pdf), [time between drains](hbm2e/wpq-watermark-drain-period.pdf), [drain marks](hbm2e/wpq-watermark-drain-marks.pdf)):

| Write rate | What starts a drain | Behavior |
|---|---|---|
| up to about 0.96 GB/s | time | the queue drains to nearly empty about every **4.3 us** |
| above about 1.1 GB/s | queue level | the queue moves mostly between about **45 and 58** entries (the mark is 55, plus overshoot) |

The period stays the same while the write rate changes. The highest level (in use for at least 1% of the time) follows the rate, as expected from a timer (14 readers):

| Write rate (GB/s) | 0.22 | 0.43 | 0.69 | 0.87 | 0.96 |
|---|---|---|---|---|---|
| Time between drains (us) | 4.4 | 4.3 | 4.2 | 4.1 | 4.4 |
| Highest level | 14 | 27 | 41 | 52 | 55 |

**Reasoning: high mark.** This test alone suggests about 58. A later test with a more direct counter shows that drains start at **55** entries, and that the queue then overshoots ([7-write-priority](hbm2e/7-write-priority/README.md)).

- With timed drains, the queue reaches 55 entries and the 4.3 us period does not change. The high mark is therefore above about 55.
- At slightly higher rates, the regular drains to empty become much rarer. Another cause now starts the drains.
- At high rates, the number of rises jumps at levels 57-59, for 8, 11 and 14 readers and on both tested pseudo-channels.
- The queue still reaches 64, because writes keep arriving when a drain starts.

**Reasoning: low mark, about 45.**

- At high rates, the queue rarely rises through levels below 36, and often through every level from 50 to 56. So most drains stop between 36 and 50.
- Half of the drains stop below 44-46, in every load that reaches the high mark.
- The change is gradual, not a step. Either the controller does not stop at one fixed level, or writes still in progress blur it.

**What is not proven.** The counters give totals, not a trace of single drains. The low mark is the simplest reading of these totals. The controller may adapt them to the load, and other access patterns are not tested.

**DDR5** drains differently ([ddr5/7-write-priority](ddr5/7-write-priority/README.md)). A drain starts at 23 of 40 entries, or about every 3.9 us at low rates. Above about 1.2 GB/s, drains always start 0.65 us after the last one ends, so the queue grows well past 23 before the next drain.

**More about the controller.** [hbm2e/common/README.md](hbm2e/common/README.md) lists the HBM2e tests with their answers. The first nine tests cover:

- read latency under writes
- the read queue
- the row policy
- row hits
- coupling of the pseudo-channels
- the drain timer
- the priority of old writes
- hidden counters
- bank isolation under writes

We repeated these nine tests and tests 10 to 13 on DDR5. [ddr5/README.md](ddr5/README.md#controller-tests) compares the two memories.

Tests 10 to 13 follow the path from the core:

- [Test 10](hbm2e/10-core-to-wpq/README.md) follows writes from the core to the WPQ.
- [Test 11](hbm2e/11-wpq-hits/README.md) examines lines that are still in the WPQ.
- [Test 12](hbm2e/12-full-tor/README.md) examines the counters of a full TOR.
- [Test 13](hbm2e/13-l3-hit-wait/README.md) shows that even L3 hits then wait in the ingress queue of the CHA.

Tests 14 to 18 ran on HBM2e only. They ask what a control mechanism must measure, and how fast it must react:

- [Test 14](hbm2e/14-same-queue-more-banks/README.md): the WPQ level alone does not show the harm. The number of banks matters.
- [Test 15](hbm2e/15-rows-not-requests/README.md): a write costs about 52 ns of bank time for a new row, plus 9 ns per line.
- [Test 16](hbm2e/16-who-is-the-cause/README.md): the core with the highest bandwidth is often not the cause.
- [Test 17](hbm2e/17-pause-the-writer/README.md): a fast, short pause of the writers protects other cores at almost no cost.
- [Test 18](hbm2e/18-how-fast/README.md): the harm starts within 0.4-1.1 us.

The [CHA map](cha-map/README.md) gives the CHA of each address and the place of each CHA on the chip.

## 5. Why does DDR5 pair its banks?

**Causes that the data excludes:**

| Possible cause | Evidence against it |
|---|---|
| The banks are not real | The BIOS and the DIMM specification both give 512. |
| The two DDR5 sub-channels work as a pair | Bit 6, probably the sub-channel bit, separates banks in timing. The row is 8 KiB, the size of one sub-channel. A pair would give 16 KiB. |
| The WPQ is too small | All banks of a pseudo-channel share the WPQ, so every pair would suffer, not only BA1 pairs. Reads show the pairing too, and they do not wait in the WPQ. |
| The bus, the core or the test | Other bank pairs reach about 2x in the same test. |

**Most likely explanation.** The controller must track the state of every bank. If two banks share one tracker, a request to one bank blocks the other. The name for this is *bank folding*. IBM patent US 7,516,264 describes it. It matches the data: the effect is on only one specific bank bit, for reads and writes alike.

**Why only DDR5?** The sizes suggest a reason:

| Per pseudo-channel | DDR5 | HBM2e |
|---|---|---|
| Physical banks | 128 | 32 |
| WPQ entries | 40 | 64 |
| WPQ entries per bank | 0.3 | 2 |

A DDR5 pseudo-channel has four times as many banks to track, but its WPQ can hold writes for at most 40 of them. Sharing trackers then costs little: 40 random writes reach about 34 different banks out of 128, and about 30 out of 64 pairs. This shows that folding would be a reasonable design. It does not prove that Intel uses it.

**How to test it.** Measure a system with one DIMM per channel, which has 64 banks per sub-channel. If the pairs then reach about 2x, the pairing depends on the number of banks. If they stay near 1x, the controller always pairs them.

## 6. What this means in practice

- **Bank partitioning and performance isolation:** on DDR5, use `ddr5/logs/map-timing.txt` (256 groups). With `ddr5/logs/map-bios.txt`, two programs can get different banks that still delay each other.
- **Rowhammer and error analysis:** use `logs/map-bios.txt`, which gives the exact physical bank.
- **HBM2e:** both maps are equivalent.
- **Bank partitioning does not isolate writes on HBM2e.** One thread that writes to one bank can take 60% of the read bandwidth of all other banks in the pseudo-channel ([9-bank-isolation](hbm2e/9-bank-isolation/README.md)).
- **The same holds on DDR5.** One thread wrote 0.69 GB/s to one bank. It took 75% of the read bandwidth of the other tested banks, even in the other DIMM ([9-bank-isolation](ddr5/9-bank-isolation/README.md)).
- **A full WPQ hurts the whole SNC cluster.** Writes then fill the request tables of the L3 slices. In the test, one thread flooded one bank. The L3-hit throughput of another core fell from 454 to 16 reads/us, and its DDR5 reads from 19 to 2 ([10-core-to-wpq](hbm2e/10-core-to-wpq/README.md)). With one writer to one bank, this does not happen below about 1 GB/s. DDR5 behaves in the same way, with a limit of about 0.7 GB/s ([ddr5/10-core-to-wpq](ddr5/10-core-to-wpq/README.md)).
- **Partitioning does not isolate the WPQ.** All banks of a pseudo-channel share it, so a program that floods its own bank can still fill the queue for others.
- **`row_size` on DDR5:** the default 2 MiB window reports 4 KiB, because it cannot reach column bit 24. Flipping one bit at a time gives 8 KiB (`ddr5/logs/row-size-test.txt`).

## 7. Limits

- We tested only node 2 (DDR5) and node 4 (HBM2e) in full. The controller tests ran on nodes 0 and 4.
- We measured the WPQ depth on two pseudo-channels per memory type.
- Another user had a job on the machine during the WPQ tests. HBM2e was almost idle, but DDR5 was in use. This affects the DDR5 burst timing, not the depth.
- We measured the drain marks for one access pattern, on two HBM2e pseudo-channels. On DDR5 the high mark comes from bursts to one bank.
- The HBM2e row size comes from the BIOS only.
- The cause of the pairing is a hypothesis.

## 8. Where the data is

| Result | Files, in `ddr5/` and `hbm2e/` | Tool |
|---|---|---|
| Address functions and bank count | `logs/map-bios.txt`, `logs/map-timing.txt`, `logs/bios-answers.csv.gz` | `adxl_check.py`, `measure` |
| Pair bandwidth | `logs/pair-bandwidth.csv` | `pair_bw` |
| WPQ depth | `logs/wpq-depth.txt`, `logs/wpq-depth.csv`, and `-run2` | `wpq_depth` |
| WPQ drain marks | `logs/wpq-watermark.txt`, `logs/wpq-watermark.csv`, and `-run2` | `wpq_watermark`, `wpq_watermark_summary.py` |
| DDR5 row size | `ddr5/logs/row-size-test.txt` | `ninth` (not in this directory) |

The [diagrams](diagrams/README.md) show the chip and the path from a core to an HBM2e bank.

The commands to repeat each test are in the [DDR5](ddr5/README.md) and [HBM2e](hbm2e/README.md) pages.
