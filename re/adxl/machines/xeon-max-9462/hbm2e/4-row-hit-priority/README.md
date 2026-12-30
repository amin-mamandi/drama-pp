# Can row hits starve a row miss?

**Answer:** not at the load we could create. A stream of row hits delays a row miss in the same bank by only about **75 ns** on average. We could not measure whether there is a fixed limit on row hits.

The setup shared by all tests is in [common/README.md](../common/README.md).

## Methodology

- 1 to 8 threads read the 16 lines of one open row again and again (row hits).
- The probe reads random other rows of the same bank, one at a time (row misses), and measures their latency.
- Two controls: the same threads read random rows of that bank, or one row of another bank.
- The activation counter shows how many reads each row activation serves.

## Results

With 8 competing threads:

| Competing reads | Rate (million/s) | Probe latency, mean (ns) | 99th percentile (ns) |
|---|---|---|---|
| none | - | 142 | 281 |
| Row hits, same bank | 66 | **217** | 538 |
| Row misses, same bank | 19 | **811** | 1136 |
| Row hits, other bank | 74 | 141 | 318 |

| One row, 8 threads | Reads per activation |
|---|---|
| Without the probe | 123 |
| With the probe | 7.7 |

## Reasoning

- **Rows stay open for a steady stream.** Without the probe, one activation serves about 120 reads.
- **A waiting row miss ends the streak soon.** Row hits arrive at 66 million per second, so only about 5 of them fit into the extra 75 ns. If hits always went first, the probe would wait much longer.
- **Row misses are the worse neighbor.** Each one occupies the bank for about 52 ns (19 million per second), so a queue of them delays the probe far more than row hits do.
- **The bank is the cause, not the bus.** The same stream on another bank adds no delay.

## Limits

- One row has only 16 lines, and a second read of a line that is still in flight does not reach memory. So at most 16 row hits can wait at once, and only about 2-3 reads were in the queue on average.
- With a fuller queue, the controller may let more hits pass. This test cannot exclude it.
- The number of reads per activation without the probe varies between runs (80-125).

## Figures

| Figure | Shows |
|---|---|
| [row-miss-latency.pdf](row-miss-latency.pdf) | latency of a row miss against the number of competing threads |
| [reads-per-activation.pdf](reads-per-activation.pdf) | reads served by one row activation, with and without row misses |

## Files

| File | Content |
|---|---|
| `run.sh` | builds and runs this test, then plots |
| `test.cpp`, `plot.py` | the test and its plots |
| `logs/log.txt` | full output, with date and machine load |
| `logs/run2/` | data of a second, identical run |
| `logs/latency.csv` | latency, rates and reads per activation for every case |
