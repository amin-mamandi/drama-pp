# Does the harm follow the number of writes or the number of rows?

**Answer:** neither alone. It follows the **bank time**: about **52 ns for each row** that a write opens, plus **9 ns for each line**. One new row costs as much as 5-6 more lines in an open row.

This continues [test 10](../10-core-to-wpq/README.md), which explains the CHA, the TOR and the ingress queue. The setup is in [common/README.md](../common/README.md). The "victim" is one core that reads L3 hits or DDR5. It does not use the flooded bank.

## Methodology

- One thread writes to one bank. It writes 1, 2, 4, 8 or 16 lines of a row, and then goes to another row.
- The rate goes from 0.5 GB/s to as fast as possible. The activation counter gives the rows per us.

## Results

| Lines per row | Highest tested rate without harm | Rows/us at that rate | Maximum flood: writes/us | Maximum flood: rows/us | L3 hits in the flood (idle: 454) |
|---|---|---|---|---|---|
| 1 | 1.0 GB/s | 15.6 | 16.4 | 16.4 | 15-17 |
| 2 | 1.5 GB/s | 12.3 | 21-22 | 15.4-15.6 | 19 |
| 4 | 2.0 GB/s | 8.2 | 31-33 | 13.5-13.9 | 25-27 |
| 8 | 2.0 GB/s | 4.2 | 40-42 | 11.9-12.3 | 34-40 |
| 16 | 3.0 GB/s | 3.3 | 50-51 | 10.3-10.4 | 46-48 |

## Reasoning

- **The number of writes is not enough.** A rate of 1.5 GB/s is harmful with one line per row, and harmless with two or more.
- **The number of rows is not enough.** With 16 lines per row, a flood does the same harm at 10 rows/us as one line per row does at 16 rows/us.
- **Bank time fits all five floods.** We fitted rows x 52 ns + lines x 9.2 ns = 1 us. The error is at most 0.3%, and the second run gives the same two values. The 52 ns agree with [test 4](../4-row-hit-priority/README.md).
- Harm starts when the writes use about 80-100% of the bank time.

**Consequence for a control mechanism:** give a new row a weight of about 6. Give a further line of an open row a weight of 1. Both counts are needed.

## Limits

- The two times come from a fit to five patterns on one bank. The five patterns also test the fit, so it is not an independent check.
- With 8 and 16 lines per row, the flood opens more rows than the pattern needs. The controller probably mixes the rows when its queue is full.
- With 8 and 16 lines per row at 3-6 GB/s, the harm is only partial (350-390 reads/us) and varies between runs.

## Figures

| Figure | Shows |
|---|---|
| [harm-vs-rows.pdf](harm-vs-rows.pdf) | L3 hits of the victim against the writes per us, the rows per us, and the bank time |

## Files

`run.sh` builds and runs the test, then plots. `test.cpp` and `plot.py` are the test and its plots, and `../common/victim.h` has the writers and the victim. The results are in `logs/log.txt` and `logs/rows.csv`. `logs/run2/` is a second, identical run.
