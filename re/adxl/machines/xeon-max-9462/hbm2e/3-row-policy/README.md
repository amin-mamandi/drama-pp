# Which page policy does the controller use?

**Answer:** the controller uses open page with a **short, fixed idle timer**. A row stays open while accesses to it keep coming. The controller closes it about 80-110 ns after the last one. For programs with few row hits, this looks almost like a closed-page memory.

All tests share the setup in [common/README.md](../common/README.md).

## Methodology

**Pairs of reads (`test.cpp`).**

- Start a read of line A, wait a set time, then measure a read of line B. The first read is a prefetch, so the CPU does not wait for its data.
- B is in the same row as A, in another row of the same bank, or in another bank.
- While A's row is open, a read of the same row is fast, and a read of another row in that bank is slow. Once the row is closed, all three cases take the same time.
- The test measures 1,500 pairs per point, on an idle channel and with 1 or 6 readers on the other 31 banks.

**A steady stream (`policy.cpp`).**

- One thread reads or writes one line at a fixed interval, either in one row or in random rows of one bank.
- Counters give the lines per row activation and the commands with auto-precharge.
- Counters also give the reason for each precharge. The reason is a conflict (an access needs another row) or the idle timer (Intel calls it "page table").

**Reads per visit (`adapt.cpp`).** The test sends one read at a time, at a fixed interval. Each row gets K reads before the next row. If the controller learned that reads return to a row, activations per read would fall with K.

## Results

Median latency of the second read in ns, idle channel (range over both runs):

| Second read | Delay up to 70 ns | Delay 120 ns to 5 us |
|---|---|---|
| Same row | **111-116** | 127-131 |
| Other bank | 127-130 | 127-131 |
| Other row, same bank | **147-150** | 127-131 |

With 6 readers on the other banks, the change happens at the same delay.

Steady reads (`logs/policy.csv`). The last two columns are precharges per activation:

| Pattern | Interval | Lines per activation | Closed by conflict | Closed by idle timer |
|---|---|---|---|---|
| One row | 30 ns | 91 | 0.10 | 0.05 |
| One row | 75 ns | 40 | 0.05 | 0.09 |
| One row | 85 ns | 5 | 0.01 | 0.88 |
| One row | 100 ns | 2.1 | 0.00 | 0.94 |
| One row | 130 ns and more | 1.0-1.1 | 0.00 | 0.95-0.97 |
| Random rows | 100 ns | 1.0 | **0.93** | 0.00 |
| Random rows | 120 ns | 1.0 | 0.67 | 0.28 |
| Random rows | 130 ns | 1.0 | 0.11 | **0.85** |

- Commands with auto-precharge: 0% for one row. For random rows, 11% at 60 ns, 2% at 100 ns, and 0% from 150 ns.
- Writes change at about the same intervals. They stay at 4 lines per activation below 90 ns, because this thread cannot write faster than one line per 89 ns.
- A second run gave the same picture. The largest difference is at the 80 ns edge (22 and 32 lines per activation).

**No adaptation** (`activations-per-read.pdf`): both runs give 1.02-1.07 activations per read. This holds for every K from 1 to 64 and every interval from 100 to 1000 ns. [DDR5](../../ddr5/3-row-policy/README.md) falls to about 0.5 in the same test.

## Reasoning

- **The row closes after about 80 ns.** From that delay on, the advantage of the same row and the penalty of another row disappear within 10-40 ns.
- **Each hit restarts the timer.** With one read every 75 ns, a row serves 40 lines, so it stays open for about 3 us. A timer that starts at the activation would close it after one or two lines.
- **It is not plain open page.** There, one row would stay open at any interval, and random rows would always close by conflict.
- **It is not closed page with auto-precharge.** Almost all commands leave the row open.
- **The limit is not sharp.** Between intervals of 80 and 130 ns, some rows close and others do not. An access that opens the row also reaches it later than a hit does, which can explain part of this.
- **A single read takes about 130 ns** from the CPU's view. The row is therefore already closing when the data arrives. A program that waits for one read before it sends the next never gets a row hit.
- **Row hits need reads that are in flight together.** Test 4 shows that a row does stay open while more reads for it keep arriving.
- **For timing tools** such as `measure`: the two reads of a pair must overlap. With a pause of 100 ns between them, a row conflict is invisible.

## Limits

- We measure the delay at the CPU. It equals the delay at the controller only if both reads take the same path, which is likely here.
- The timer does not adapt in the patterns we tested, which use one bank and one thread. A busy channel could behave differently.
- The steady streams ran on an idle channel, on pseudo-channel 0 only.
- Some points near 10 us are slower in some runs, for all three cases. We did not find the cause. They do not change the result.

## Figures

| Figure | Shows |
|---|---|
| [second-read-latency.pdf](second-read-latency.pdf) | latency of a second read against its delay after the first one, on an idle and on a busy channel |
| [activations-per-read.pdf](activations-per-read.pdf) | row activations per read, when one row gets several reads in sequence |

## Files

| File | Content |
|---|---|
| `run.sh` | builds and runs this test, then plots |
| `test.cpp`, `plot.py` | the test with pairs, and all plots |
| `policy.cpp`, `logs/policy.txt`, `logs/policy.csv` | the test with steady streams, its output and its data |
| `adapt.cpp`, `logs/adapt.txt`, `logs/adapt.csv` | the test with several reads per row, its output and data |
| `logs/log.txt` | full output, with date and machine load |
| `logs/run2/` | data of a second, identical run |
| `logs/latency.csv` | median, 10th and 90th percentile for delays from 0 to 20 us |
