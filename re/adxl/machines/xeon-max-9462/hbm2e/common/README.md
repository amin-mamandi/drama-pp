# HBM2e controller tests: shared setup

| Test | Question | Short answer |
|---|---|---|
| [1-read-latency](../1-read-latency/README.md) | Do writes delay reads? | Yes, mostly the slowest reads, also on the other pseudo-channel. Not on another channel. |
| [2-read-queue-depth](../2-read-queue-depth/README.md) | How many reads can wait? | At most 35 per pseudo-channel, shared by all banks. |
| [3-row-policy](../3-row-policy/README.md) | Which page policy is used? | Open page with a fixed idle timer: a row closes about 80-110 ns after its last access. |
| [4-row-hit-priority](../4-row-hit-priority/README.md) | Can row hits starve a row miss? | Not at the load we could create: about 75 ns extra delay. |
| [5-channel-coupling](../5-channel-coupling/README.md) | Do the two pseudo-channels drain together? | Yes. |
| [6-drain-timer](../6-drain-timer/README.md) | Is the drain timer tied to refresh? | No. It fits an age limit of about 4 us. |
| [7-write-priority](../7-write-priority/README.md) | When does a write get a higher priority? | By age: at about 1.9, 2.4 and 2.8 us. A drain starts at about 4 us, or at 55 entries. |
| [8-hidden-counters](../8-hidden-counters/README.md) | Which undocumented counters can we use? | A list, with checks. Best: commands per bank, and drain mode. |
| [9-bank-isolation](../9-bank-isolation/README.md) | Which banks lose reads when another program writes? | All banks of the pseudo-channel. The target bank can lose 99%. |
| [10-core-to-wpq](../10-core-to-wpq/README.md) | Where do writes wait before the WPQ? | In the TOR (26 per CHA), the CHA ingress queue, then the core. Then even L3 hits and DDR5 reads of other cores wait. |
| [11-wpq-hits](../11-wpq-hits/README.md) | What happens to a line that is still in the WPQ? | A read saves one of its two DRAM commands. A second write merges, up to about 2-3 us. |
| [12-full-tor](../12-full-tor/README.md) | What do the counters show when a TOR is full? | The reject counters show nothing. The TOR has more than 26 entries, but writes get only 26. |
| [13-l3-hit-wait](../13-l3-hit-wait/README.md) | Where does an L3 hit wait when the WPQ is full? | In the CHA ingress queue, behind older requests. In the TOR it takes only 12 ns. |
| [14-same-queue-more-banks](../14-same-queue-more-banks/README.md) | Is a full WPQ enough to hurt other cores? | No. With one writer, one bank leaves 3% of the L3 hits, and 16 banks leave 81%, at the same WPQ level. |
| [15-rows-not-requests](../15-rows-not-requests/README.md) | Does the harm follow the writes or the rows? | The bank time: about 52 ns per row plus 9 ns per line. |
| [16-who-is-the-cause](../16-who-is-the-cause/README.md) | Is the core with the highest bandwidth the cause? | No. 4 x 17 GB/s is harmless, and 1.05 GB/s to one bank is not. |
| [17-pause-the-writer](../17-pause-the-writer/README.md) | Does a short pause of the writers help? | Yes, for 0.3% of the write rate, if it comes fast enough. A software monitor is too slow. |
| [18-how-fast](../18-how-fast/README.md) | How fast does the harm start? | In 0.4-1.1 us. It lasts until the bank has written the burst. |

The DDR5 results are in [ddr5/README.md](../../ddr5/README.md#controller-tests).

## Setup

- **Machine:** Xeon CPU Max 9462, SNC4, HBM2e in flat mode, `performance` governor.
- **Memory:** 4 GiB in 2 MiB pages on HBM node 4.
- **CPUs:** node 0, the nearest node. The probe runs on CPU 4, writers on CPUs 1 and 33, readers on the other CPUs of the node. CPU 36, the other thread of the probe's core, is normally unused.
- **Machine load:** another user ran low-priority jobs on most cores. They used DDR5 at 2-6 GB/s per pseudo-channel and almost no HBM2e. They can add latency outliers, so rely on medians and on differences between cases.

## Methodology

- **Finding one bank.** The tests need no physical addresses and no root. Two lines in different rows of one bank delay each other. This timing test finds 512 rows in one bank. Address bits from the BIOS map then give:
  - the other 31 banks
  - the 16 lines of a row
  - the other pseudo-channel (bit 6)
  - another channel (bit 8)
- **Checking the target.** A short burst of writes shows which counter unit receives them. It gets 91% of all HBM2e writes during the burst.
- **Load.** Readers send random row-miss reads, many at a time. Writers use non-temporal stores with a set number of cycles between them (2.7 GHz clock).
- **Latency.** The probe sends one read at a time and measures it with `rdtsc`. The test ignores reads above 30 us, because the probe was interrupted during them.
- **Queues.** The occupancy counter with threshold N counts the cycles with at least N entries. With edge detection, it counts how often the queue rises to N.
- **Refresh.** Counter event `0x45` (umask `0x04` or `0x20`) is not in Intel's list for this CPU. We use it because it has this meaning on earlier Xeons, and test 6 confirms its rate with latency.

## Repeat

```bash
common/run.sh             # all tests, a few minutes, no root
common/run.sh 3 6         # only tests 3 and 6
OUT=run2 common/run.sh    # keep the main results, write to logs/run2/ in each test
MEM=ddr5 common/run.sh    # tests 1 to 13 on DDR5, results in ../ddr5/<test>/
../plot-all.sh             # draw all figures again, no measurements
```

This needs 4 GiB in 2 MiB pages on node 4, `perf_event_paranoid` at 0 or lower, and matplotlib.

Each test also has its own `run.sh`. Data goes to `<test>/logs/`, figures to `<test>/*.pdf`.

`lab.h` has the shared code. `victim.h` has the writers and the victim core of tests 14 to 18. The plot style is in [`plotstyle.py`](../../../../plotstyle.py): every plot fits one column of a two-column paper, and `save()` puts the legend where nothing is drawn. Each run tests one pseudo-channel. The memory that the kernel gives determines which one.
