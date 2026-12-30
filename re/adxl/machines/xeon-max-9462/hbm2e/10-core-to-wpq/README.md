# Where do writes wait between the core and the WPQ?

**Answer:** one bank can take about 1.05 GB/s of writes. When it gets more, the queues fill from the memory side back to the core, in this order:

1. the WPQ (64 entries)
2. the TOR of the CHA (26 entries per CHA)
3. the CHA ingress queue
4. the store buffer of the core

After that, the core stalls. **All reads that need a full CHA then wait too, even L3 hits and DDR5 reads.** One writer thread reduces the L3-hit throughput of another core from 454 to 16 reads/us.

A CHA is a home agent. Each L3 slice has one, and each SNC cluster has 10. The address of a line selects its CHA. The TOR is the table of requests that a CHA is working on. The setup is in [common/README.md](../common/README.md).

## The path

| Stage | Holds | Who leaves first | Time there when full |
|---|---|---|---|
| Store buffer of the core | about 110 writes, half of that when the other hardware thread is busy | not tested | up to 110 x 61 ns |
| Fill buffers of the core (reads) | 16 | not tested | - |
| CHA ingress queue | up to about 31 per CHA, about 7 per writing thread | in order: a blocked request also blocks those behind it | 61 ns per request ahead |
| **TOR of a CHA** | **26 requests from cores**, reads or writes | next stage decides | 1.6 us with one CHA, 8-11 us with all ten |
| WPQ of a pseudo-channel | 64 | [by age, or at 55 entries](../7-write-priority/README.md) | - |
| Bank | one write per 61 ns (random rows) | | |

Idle read latency: L1 1.9, L2 5.5, L3 25, DDR5 103 ns (dependent reads), and HBM 129 ns (one timed read at a time).

## Methodology

All writes go to random rows of one HBM bank, with 512-bit non-temporal stores (one store per line).

- **CHA of a line.** Write one line many times and see which CHA counts the requests. The [CHA map](../../cha-map/README.md) has the full address function.
- **Part 2, fill buffers.** One core does independent random loads. The counter `L1D_PEND_MISS.PENDING` with threshold N shows how often N loads are in progress.
- **Part 3, bursts.** One thread sends a burst of 8 to 512 writes every 60 us. Counters with threshold and edge detection give the highest level in each queue.
- **Part 3, writes held.** The core issues the last write of a long burst when only the held writes remain in the path. So held = burst size - issue time / 61 ns.
- **Part 4, constant load.** 1 to 12 threads write to, or read from, one bank, through one CHA or all ten.
- **Part 5, shares.** Two CHAs write to the same full WPQ, with different numbers of threads.
- **Part 6, victims.** Another core reads from other places, while the first ones flood the bank.

## Results

**Fill order** (one thread, one CHA, highest level):

| Burst | WPQ | TOR | Time until the core issued all writes |
|---|---|---|---|
| 32 | about 30 | about 20 | about 35 ns |
| 72 | 63 | 23 | about 65 ns |
| 96 | 63 | 26 | about 85 ns |
| 192 | 64 | 26 | 0.3-0.4 us |
| 256 | 64 | 26 | 3.1 us |
| 512 | 64 | 26 | 18.7 us |

The ingress peak in `queue-fill.pdf` jumps between 3 and 20 in short bursts. Use its average under constant load instead.

**Constant writes to one bank** (1.05 GB/s in all cases, WPQ at 63):

| CHAs | Threads | TOR, all CHAs | Ingress, all CHAs | Time in the TOR |
|---|---|---|---|---|
| 1 | 1 | 26 | 7 | 1.6 us |
| 1 | 4 | 26 | 30 | 1.6 us |
| 10 | 1 | 142-146 | 6 | 8.6 us |
| 10 | 4 | 176-182 | 28 | 10.6 us |

**Shares of a full WPQ:**

| Threads on CHA 0 : CHA 1 | Requests waiting | Writes/us |
|---|---|---|
| 1 : 1 | 33 : 33 | 8.2 : 8.2 |
| 3 : 1 | 48 : 33 | 8.2 : 8.2 |
| 6 : 1 | 57 : 3 | 11.9 : 4.5 |

**Reads of one other core** (reads/us):

| Load on one HBM bank | L3 hits | DDR5 | HBM, other channel | HBM, other bank |
|---|---|---|---|---|
| none | 454 | 19 | 18 | 18 |
| 1 writer, 1.0 GB/s (WPQ not full) | 454 | 19 | 18 | 12-13 |
| **1 writer, WPQ full, one CHA** | 89 | 10 | 10 | 10 |
| **1 writer, WPQ full, all CHAs** | **16** | **2** | **2** | **2** |
| 4 writers, WPQ full, all CHAs | 7 | 0.6 | 0.6 | 0.6 |
| 10 readers, all CHAs | 454 | 19 | 16 | 5 |
| 10 readers, one CHA | 5 | 3 | 3 | 3 |

**Latency with one writer on one CHA** (median): an L3 hit in that CHA takes about 500 ns instead of 39 ns. A DDR5 read takes about 540 ns instead of 106 ns. Reads through the other CHAs are normal. With all CHAs, the medians stay normal, but the slowest 1% take about 5 us, and 12-14 us with four writers.

A core in the next SNC cluster that reads its own L3 slices sees no change (39 ns).

## Reasoning

- **The TOR limit is 26.** With four writers on one CHA, at least 26 entries are in use 92% of the time, and 27 never. Reads stop at the same average (25.8). The table itself is larger: [test 12](../12-full-tor/README.md) sees up to 30 entries for short times, but never more than 26 full-line writes.
- **As far as we can see, the TOR has no timer or watermark of its own.** It sends a write as soon as the WPQ has a free entry. While the WPQ has space, a write stays less than 0.1 us in the TOR. When the WPQ is full, it stays at 63, so a write uses each free entry at once.
- **The WPQ takes writes equally from each CHA, not from the oldest first.** With 3 : 1 threads, CHA 0 has more requests waiting, but both get 8.2 writes/us. The 6 : 1 case differs because CHA 1 often has nothing to send (3 waiting). We think that the full ingress queue of CHA 0 also delays the other core, before its requests reach CHA 1.
- **The ingress queue works in order.** An L3 hit needs no memory, but it must wait for the queue ahead of it. This takes about 7 requests x 61 ns = 430 ns, plus its normal latency. [Test 13](../13-l3-hit-wait/README.md) measures this directly.
- **The store buffer holds the rest.** With one CHA, the path holds 204-208 writes. The WPQ, TOR and ingress queue hold about 97 of them, so about 110 are in the core. With the other hardware thread busy, the path holds 150, which is 56 fewer. Both fit a store buffer of 112 entries that two active threads share equally.
- **Why writes are worse than reads.** Ten readers of one bank, over all CHAs, fill only about 75 TOR entries in total, so no TOR is full. One writer has far more requests under way, because stores do not wait for their data to reach memory.

## What this means

- **A full WPQ in one bank is a problem for the whole SNC cluster**, not only for that pseudo-channel. Separate banks, channels, or even memory types (DDR5 and HBM) do not protect a program when the TORs are full.
- **A write limit per bank helps.** A rate of 1.0 GB/s is a little below the limit of one bank. It does not affect L3 hits, DDR5 or other channels. Other banks in the same pseudo-channel still lose about 30%.
- **For tests of the WPQ:** 64 writes fill the WPQ only if none leave. Use bursts of 72 or more, and more than about 200 to stall the core.

## Limits

- The ingress counter (event `0x11`) comes from earlier Xeons and is not in Intel's list for this CPU. Its values fit the latencies above.
- We did not measure the L2 queue between the core and the CHA.
- We infer from the size which stage of the core holds a write. We do not count it directly.
- We did not test a core in another SNC cluster that reads memory of this cluster.
- With all ten CHAs, the "held" method does not give a constant value, so we use only the one-CHA value.
- One bank with random rows is the worst case. [DDR5](../../ddr5/10-core-to-wpq/README.md) behaves in the same way.

## Figures

| Figure | Shows |
|---|---|
| [queue-fill.pdf](queue-fill.pdf) | highest level of the WPQ, the TOR and the ingress queue, against the burst size |
| [tor-level.pdf](tor-level.pdf) | share of time with at least N writes in the TOR |
| [other-core-reads.pdf](other-core-reads.pdf) | reads per second of another core under three loads, compared with idle |

## Files

| File | Content |
|---|---|
| `run.sh` | builds and runs this test, then plots |
| `test.cpp`, `cha.h`, `plot.py` | the test, the CHA counters, the plots |
| `logs/log.txt` | full output, with date and machine load |
| `logs/latency.csv`, `logs/fill-buffers.csv` | parts 1 and 2 |
| `logs/bursts.csv`, `logs/held.csv` | part 3 |
| `logs/steady.csv`, `logs/tor-levels.csv` | part 4 |
| `logs/shares.csv` | part 5 |
| `logs/victims.csv`, `logs/throughput.csv` | part 6 |
| `logs/run2/` | data of a second, identical run |
