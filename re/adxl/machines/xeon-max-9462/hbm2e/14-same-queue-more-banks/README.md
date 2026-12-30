# Is a full write queue enough to hurt other cores?

**Answer:** no single number is enough. We compared loads with an equally full WPQ. One writer leaves the victim **3%** of its L3 hits with one bank, and **81%** with 16 banks. At the same 2 GB/s, one bank is harmful and two banks are harmless. But with 4 or more writers, even 32 banks are harmful.

This continues [test 10](../10-core-to-wpq/README.md), which explains the CHA, the TOR and the ingress queue. The setup is in [common/README.md](../common/README.md). The "victim" is one core that reads L3 hits or DDR5. It does not use the flooded bank.

## Methodology

- 1, 4 or 8 threads write to random rows of 1 to 32 banks of one pseudo-channel, as fast as they can.
- As a control, one thread writes at 2 GB/s to the same sets of banks.
- We count the time in which the WPQ has at least 55 of its 64 entries in use.

## Results

L3 hits of the victim in reads/us (run 1, idle is 454):

| Banks | Write rate (GB/s) | 1 writer | 4 writers | 8 writers | 1 writer, 2 GB/s |
|---|---|---|---|---|---|
| 1 | 1.05 | **15** | 6 | 4 | **19** |
| 2 | 2.1 | 27 | 10 | 6 | **454** |
| 4 | 4.2 | 55 | 17 | 11 | 454 |
| 8 | 8.0 | 147 | 31 | 22 | 454 |
| 16 | 13.3 | **370** | 54 | 36 | 454 |
| 32 | 15.0-16.3 | 454 | **66** | **43** | 454 |

The WPQ has at least 55 entries in use for more than 99% of the time in all floods. The exception is 1 writer with 32 banks (30%).

## Reasoning

- **The level of the WPQ does not show the harm.** It is the same for 4 and for 370 reads/us.
- **The write rate does not show it either.** 1 GB/s to one bank is harmful, and 2 GB/s to two banks is not.
- **The harm is a waiting time.** More banks empty the WPQ faster, so each request waits less. With one writer, twice the banks give about twice the L3 hits, up to 8 banks.
- **A second cause exists.** Several writers can fill the WPQ with 32 banks too. The limit is then the data bus, at about 16 GB/s, and not a bank. Each bank has only about 2 of the 64 entries.

**Consequence for a control mechanism:** the number of waiting writes **per bank** finds the one-bank case, which the total level cannot separate. It does not find the case of many writers and many banks. That case needs a second rule.

## Limits

- The WPQ counter gives the total. We infer the entries per bank from the uniform load.
- All writes go to random rows.

## Figures

| Figure | Shows |
|---|---|
| [harm-vs-banks.pdf](harm-vs-banks.pdf) | L3 hits of the victim against the number of banks |
| [queue-vs-banks.pdf](queue-vs-banks.pdf) | share of time with a nearly full WPQ, for the same loads |

## Files

`run.sh` builds and runs the test, then plots. `test.cpp` and `plot.py` are the test and its plots, and `../common/victim.h` has the writers and the victim. The results are in `logs/log.txt` and `logs/banks.csv`. `logs/run2/` is a second, identical run.
