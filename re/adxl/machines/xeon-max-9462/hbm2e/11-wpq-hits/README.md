# What happens to a line that is still in the WPQ?

**Answer:** the controller finds it. A **read** of such a line sends only **one of the two DRAM read commands**, saves about 20 ns, and does not force the write out. A **second write** merges into the waiting one: one entry, one DRAM write. After about 2-3 us in the queue, a write can no longer merge, although reads still find it.

Setup: [common/README.md](../common/README.md). One line is two commands on HBM2e.

## Methodology

- One thread works on bank 0. Every 20 us it writes a line, waits 0.2 to 10 us, and then reads that line, reads another line, or writes the line again.
- 0, 4 or 11 readers use the other 31 banks. With many reads pending, a write waits in the WPQ for up to about 4 us ([test 6](../6-drain-timer/README.md)). Without readers, it leaves after about 0.06 us, so there is nothing to find.
- The hidden per-bank counters ([test 8](../8-hidden-counters/README.md)) count the commands of bank 0 only.

## Results

11 readers, commands to bank 0 per round:

| Time after the write | Read commands, same line | Read commands, another line | Write commands, line written twice | Second write finds the first (`WPQ_WRITE_HIT`) |
|---|---|---|---|---|
| 0.2 us | **1.0** | 2.0 | **2.0** (one line) | 99-100% |
| 1 us | 1.0 | 2.0 | 2.1 | 97-98% |
| 2 us | 1.1 | 2.0 | 2.2 | 92-93% |
| 2.5 us | 1.1 | 2.0 | 2.6 | 90% |
| 3 us | 1.2 | 2.0 | 3.4 | 81-82% |
| **3.5 us** | 1.4 | 2.0 | **4.0** (two lines) | **65-66%** |
| 4 us | 1.6 | 2.0 | 4.0 | 46-49% |
| 5 us | 2.0 | 2.0 | 4.0 | 0% |

- **Read latency (median):** 182-188 ns for the waiting line, 205-210 ns for another line, up to 2 us after the write.
- **Reads near 3.5 us are slow** (median 520-670 ns) for both lines, because the drain of the waiting write starts then.
- **Without readers,** every read takes two commands and every write goes to DRAM.

## Reasoning

- **A read hit is partial.** Exactly one command remains, not zero. We do not know why. Perhaps the first command is sent before the queue has been searched, and only the second is saved.
- **A read hit does not push the write out.** The average number of WPQ entries is the same with and without the read.
- **A merge does not restart the age.** A write that is repeated after 2 us leaves at about the same time as one that is not repeated. Restarting would keep it about 2 us longer, and the counter shows 0.1-0.2 us.
- **Old writes do not merge.** At 3.5 us, two thirds of the second writes still find the first one in the queue, but none merges. So the queue finds the line and refuses the merge. This fits the higher priorities that a write gets at about 1.9, 2.4 and 2.8 us ([test 7](../7-write-priority/README.md)): the controller seems to lock an entry that is about to leave.
- **The hit events work on HBM2e, with a umask.** Intel lists them only for DDR5, without one. On HBM2e, use umask 1 for PCH0 and 2 for PCH1. `WPQ_WRITE_HIT` (`0x24`) counts one per second write that finds the line. `WPQ_READ_HIT` (`0x23`) is less clear: it rises by one for a read hit **and** for a write that can merge, and stops at about 3 us, when the read still saves a command. It also counts about 0.24 per single write, for an unknown reason.

## What this means

- Repeated writes to one line do not always reach the bank. A test or an attack that needs many writes to one bank must use different lines.
- A read right after a write to the same line still costs a DRAM access.

## Limits

- The hit events were checked on one pseudo-channel (PCH0), so umask 2 for PCH1 is what we expect, not a test.
- Tested with non-temporal full-line writes, single reads, and one bank. DDR5 was not tested.

## Figures

| Figure | Shows |
|---|---|
| [read-after-write.pdf](read-after-write.pdf) | read commands for a line that was just written, against the delay |
| [write-after-write.pdf](write-after-write.pdf) | write commands for a line that is written twice, against the delay |

## Files

`run.sh`: builds and runs the test, then plots. `test.cpp`, `plot.py`: the test and its plots. `logs/log.txt`, `logs/hits.csv`: results. `logs/run2/`: a second, identical run.
