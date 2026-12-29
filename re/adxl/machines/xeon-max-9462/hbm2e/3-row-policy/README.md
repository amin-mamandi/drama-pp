# How long does the controller keep a row open?

**Answer:** about **80 ns** after a read starts, if no other read to that row arrives. HBM2e here works almost like a closed-page memory.

The setup shared by all tests is in [common/README.md](../common/README.md).

## Methodology

- Start a read of line A, wait a set time, then measure a read of line B. The first read is a prefetch, so the CPU does not wait for its data.
- B is in the same row as A, in another row of the same bank, or in another bank.
- While A's row is open, a read of the same row is fast, and a read of another row in that bank is slow. Once the row is closed, all three cases take the same time.
- 1,500 pairs per point, on an idle channel and with 1 or 6 readers on the other 31 banks.

## Results

Median latency of the second read in ns, idle channel (range over both runs):

| Second read | Delay up to 70 ns | Delay 120 ns to 5 us |
|---|---|---|
| Same row | **111-116** | 127-131 |
| Other bank | 127-130 | 127-131 |
| Other row, same bank | **147-150** | 127-131 |

With 6 readers on the other banks, the change happens at the same delay.

## Reasoning

- **The row closes after about 80 ns.** From that delay on, the advantage of the same row and the penalty of another row disappear within 10-40 ns.
- **A single read takes about 130 ns** from the CPU's view. The row is therefore already closing when the data arrives. A program that waits for one read before it sends the next never gets a row hit.
- **Row hits need reads that are in flight together.** Test 4 shows that a row does stay open while more reads for it keep arriving.
- **For timing tools** such as `measure`: the two reads of a pair must overlap. With a pause of 100 ns between them, a row conflict is invisible.

## Limits

- The delay is measured at the CPU. It equals the delay at the controller only if both reads take the same path, which is likely here.
- The policy might adapt to the access pattern. We tested only pairs of reads.
- Some points near 10 us are slower in some runs, for all three cases. We did not find the cause. They do not change the result.

## Files

| File | Content |
|---|---|
| `test.cpp`, `plot.py` | the test and its plot |
| `log.txt` | full output, with date and machine load |
| `plot.pdf` | the plot |
| `run2/` | data of a second, identical run |
| `latency.csv` | median, 10th and 90th percentile for delays from 0 to 20 us |
