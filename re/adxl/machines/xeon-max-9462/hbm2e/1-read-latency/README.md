# Do writes and their drains delay reads?

**Answer:** yes. Writes delay mostly the slowest reads. They also delay reads on the other pseudo-channel of the same channel, but not on another channel.

All tests share the setup in [common/README.md](../common/README.md).

## Methodology

- 12 readers keep the read queue of one pseudo-channel busy. One writer adds writes at a set rate.
- The probe measures 300,000 single reads per case. It reads the loaded pseudo-channel, the other pseudo-channel of the same channel, or another channel.

## Results

The table gives the 99th percentile of the read latency in ns. An idle channel has 352 ns.

| Write rate (GB/s) | Same pseudo-channel | Other pseudo-channel | Other channel |
|---|---|---|---|
| 0 (reads only) | 1158 | 467 | 370 |
| 0.43 | 1322 | 733 | 367 |
| 0.96 | 1448 | **807** | 404 |
| 1.08 | 1522 | 582 | 359 |
| 2.03 | **1754** | 490 | 353 |

The average on the same pseudo-channel changes much less: 308 ns with reads only, and 337-359 ns with writes.

## Reasoning

- **Few reads pay for the writes.** Writes raise the slowest 1% by up to 50%, but the average by at most 17%. This fits a controller that collects writes and then sends them in batches. Only the reads that arrive during a batch wait.
- **The pseudo-channels are not independent.** With writes on one, the slowest reads on the other get up to 1.7x slower. Test 5 shows why: both drain together.
- **The timed drains hurt the other pseudo-channel most.** Its latency peaks at 0.96 GB/s, the highest rate with timed drains (see [RESULTS.md](../../RESULTS.md), section 4). Those drains are large. Above that rate, drains are smaller and more frequent, and the latency falls again.
- **Other channels are safe.** To isolate programs from each other's writes, give them different channels, not only different banks or pseudo-channels.

## Limits

- The probe competes with 12 readers for the CPU's own paths too. The control on another channel shows that this effect is small.
- The time trace (`latency-over-time.pdf`) shows single slow reads, but no clear regular pattern.

## Figures

| Figure | Shows |
|---|---|
| [p99-vs-write-rate.pdf](p99-vs-write-rate.pdf) | 99th-percentile read latency against the write rate, for reads to the same pseudo-channel, the other pseudo-channel and another channel |
| [latency-distribution.pdf](latency-distribution.pdf) | share of reads slower than a given latency, for four loads |
| [latency-over-time.pdf](latency-over-time.pdf) | latency of single reads during 40 us, with reads and 1.0 GB/s of writes |

## Files

| File | Content |
|---|---|
| `run.sh` | builds and runs this test, then plots |
| `test.cpp`, `plot.py` | the test and its plots |
| `logs/log.txt` | full output, with date and machine load |
| `logs/run2/` | data of a second, identical run |
| `logs/summary.csv`, `logs/distribution.csv`, `logs/trace.csv` | percentiles, full distribution, single reads over time |
