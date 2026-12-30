# Which banks lose read bandwidth when another program writes?

**Answer:** the target bank loses almost all of it. The other banks of the pseudo-channel also lose read bandwidth. One thread that writes **0.68 GB/s to one bank** takes **99%** of another thread's read bandwidth in that bank. At about 0.9 GB/s, all other banks lose about **60%**. The same rate spread over 24 banks costs only 9%.

This test uses two hidden counters: read and write commands **per bank**, and commands **inside or outside of drains** (event `0x04`). See [8-hidden-counters](../8-hidden-counters/README.md). The setup is in [common/README.md](../common/README.md).

## Methodology

- **Part 1:** eight threads read, each from its own bank (0-7). One more thread writes to random rows of 24 other banks, of one other bank (31), or of bank 0. The per-bank counters give the read bandwidth of each bank.
- **Part 2:** 12 threads read random banks, and one writes at a set rate. Event `0x04` and the drain cycles give the bandwidth inside and outside of drains.

## Results

**Part 1:** the table gives the read bandwidth left, compared with no writes. Drain time is the share of all time.

| Writes go to | Write rate (GB/s) | Bank 0 | Banks 1-7 | Time in drains |
|---|---|---|---|---|
| 24 other banks | 0.68 | 92% | 93% | 8% |
| 24 other banks | 0.95 | 91% | 91% | 9% |
| one other bank | 0.43 | 90% | 89% | 11% |
| one other bank | 0.68 | 71% | 71% | 31% |
| **one other bank** | 0.87 | **41%** | **36-41%** | **69%** |
| bank 0 | 0.22 | 74% | 88% | 11% |
| bank 0 | 0.43 | 41% | 84% | 11% |
| **bank 0** | 0.68 | **1%** | 80% | 20% |
| bank 0 | 0.90 | 1% | 39% | 60% |

**Part 2:** the threads use random banks. The bandwidth is in GB/s:

| Write rate | Reads outside / inside drains | Writes outside / inside drains | Writes sent in drains |
|---|---|---|---|
| 0.43 | 14.1 / 1.0 | 0.1 / 4.1 | 77% |
| 0.96 | 13.6 / 0.7 | 0.3 / 7.3 | 75% |
| 1.23 | 11.5 / 1.4 | 0.9 / 10.7 | 28% |
| 2.03 | 11.6 / 0.9 | 0.9 / 13.6 | 61% |

## Reasoning

- **A drain stops reads for the whole pseudo-channel.** Reads fall by about 90-95% during a drain, on all banks.
- **Writes to one bank make drains long.** One bank serves a write only about every 60 ns. A drain that must empty one bank's writes takes much longer than one that uses many banks at once. At 0.87 GB/s, the controller spends 69% of the time in drains, and the other banks keep about 40% of their reads.
- **The target bank suffers even more.** At 0.68 GB/s, writes use only about two thirds of what the bank can do, yet almost no reads get through. Lack of bank time does not explain this. A likely reason is that old writes get priority (test 7), and this bank always has old writes.
- **At high rates, the controller also mixes writes with reads.** Above about 1 GB/s, many writes leave outside of drains. This explains why the watermark test found no sharp low mark.
- **Bank partitioning does not protect against writes.** The program in another bank still loses up to 60%. Test 5 shows that even the other pseudo-channel is affected. Another channel is safe only while the WPQ is not full all the time: [test 10](../10-core-to-wpq/README.md) shows that a full WPQ also slows other channels, DDR5 and L3 hits.

## Limits

- Part 1 has only one thread per bank. With more read threads, the split can differ.
- Without writes, banks 2, 3, 6 and 7 get about 20% less read bandwidth than the others. We did not look for the cause. We compare all values with the same bank without writes.
- Writes are non-temporal stores to random rows, the worst case for one bank. Normal programs rarely write this way.

## Figures

| Figure | Shows |
|---|---|
| [read-bandwidth-left.pdf](read-bandwidth-left.pdf) | read bandwidth that is left, against the write rate of one thread |
| [bandwidth-in-drains.pdf](bandwidth-in-drains.pdf) | read and write bandwidth during drains and outside of them |
| [share-in-drains.pdf](share-in-drains.pdf) | share of all writes, and of all time, in drains |

## Files

| File | Content |
|---|---|
| `run.sh` | builds and runs this test, then plots |
| `test.cpp`, `plot.py` | the test and its plots |
| `logs/log.txt` | full output, with date and machine load |
| `logs/banks.csv`, `logs/drains.csv` | data of parts 1 and 2 |
| `logs/run2/` | data of a second, identical run |
