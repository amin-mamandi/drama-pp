# DDR5: what happens to a line that is still in the WPQ?

**Answer:** a **second write** merges into the waiting one, as on HBM2e, but only for about **1 us** (HBM2e: about 2 us). A **read** saves no DRAM command: it still sends the full read. On HBM2e it saves one of two commands.

This is the same test as on HBM2e: [method and code](../../hbm2e/11-wpq-hits/README.md). The setup is in [ddr5/README.md](../README.md#controller-tests). One line is one command on DDR5.

## Results

The table is for 11 readers. It gives the commands to bank 0 per round (range of two runs):

| Time after the write | Read commands, same line | Write commands, line written twice | Second write finds the first (`WPQ_WRITE_HIT`) |
|---|---|---|---|
| 0.2 us | 1.0 | **1.0** (one line) | 100% |
| 1 us | 1.0 | 1.0 | 99% |
| 1.5 us | 1.0 | 1.1 | 94-96% |
| 2 us | 1.0 | 1.5-1.6 | 64-68% |
| 2.5 us | 1.0 | 1.9 | 18-20% |
| 3 us and more | 1.0 | **2.0** (two lines) | 0-1% |

- **Read latency (median), up to 1 us after the write:** 259-264 ns for the waiting line, 275-278 ns for another line.
- **Without readers,** almost no write merges, because each write leaves the queue at once.

## Reasoning

- **The read hit exists, but it does not save the DRAM read.** `WPQ_READ_HIT` rises by one per read, and the read is about 14 ns faster. The read command still goes to DRAM. HBM2e also sends one command after a hit. So in both memories, exactly one command remains.
- **Merging stops with age.** The second write starts to miss between 1 and 2 us. The write classes of DDR5 change at 1.4, 1.6 and 2.0 us ([test 7](../7-write-priority/README.md)). On HBM2e both times are later. This supports the idea that a write cannot merge when it gets a high priority.
- **The write also leaves earlier than on HBM2e.** It waits about 2 us on average, which agrees with [test 6](../6-drain-timer/README.md).
- At 2 us, about 65% of the second writes find the first one, but only about 45% merge.

## The hit counters need a umask

Intel lists `WPQ_READ_HIT` (`0x23`) and `WPQ_WRITE_HIT` (`0x24`) for DDR5 without a umask. In that form they stayed at **zero** in our test. Use umask 1 for the first sub-channel, as on HBM2e. `WPQ_READ_HIT` also counts about 0.33 per single write, for an unknown reason.

## Limits

- Both runs used the first sub-channel. We did not test umask 2 for the second one.
- We tested full-line non-temporal writes, single reads, and one bank.

## Figures

| Figure | Shows |
|---|---|
| [read-after-write.pdf](read-after-write.pdf) | read commands for a line after a write to it, against the delay |
| [write-after-write.pdf](write-after-write.pdf) | write commands for a line that is written twice, against the delay |

## Files

`./run.sh` repeats the test and the plots. The code and `plot.py` are in [hbm2e/11-wpq-hits](../../hbm2e/11-wpq-hits/README.md). The data is in `logs/hits.csv` and `logs/log.txt`. `logs/run2/` is a second run.
