# DDR5: which page policy does the controller use?

**Answer:** the controller uses open page with an idle timer that **adapts to the access pattern**. A row that is read once closes within about 20-70 ns. If reads keep returning to the same row, rows stay open, even with 1 us between reads. HBM2e uses a fixed timer instead.

This is the same test as on HBM2e: [method and code](../../hbm2e/3-row-policy/README.md). The setup is in [ddr5/README.md](../README.md#controller-tests).

## Does it adapt? (`adapt.cpp`, `activations-per-read.pdf`)

One read at a time goes to one bank. Each row gets K reads before the next row. A fixed timer that closes rows would need one activation for every read. The table gives activations per read (range of two runs):

| Reads per row (K) | DDR5, every 200 ns | DDR5, every 1000 ns | HBM2e, 200 ns | HBM2e, 1000 ns |
|---|---|---|---|---|
| 1 | 1.03-1.05 | 1.08-1.09 | 1.02-1.04 | 1.06 |
| 4 | 0.68-0.69 | 0.77-0.82 | 1.02 | 1.06 |
| 16 | **0.51-0.54** | **0.63-0.76** | 1.02 | 1.06 |
| 64 | **0.45-0.46** | 0.60-0.96 | 1.02 | 1.06 |

- With K = 1, the idle timer closes most rows (0.8-0.9 idle precharges per read). With K = 64 at 1000 ns, it closes few (0.02-0.17).
- So the time that a row stays open depends on earlier accesses. A fixed timer cannot do this.
- At 1000 ns the two runs differ more. The controller refreshes every bank about every 2 us, which also closes the row.

## Other results

- **Pairs of reads** (`test.cpp`): on an idle channel, a second read to the same row is faster only if it comes within about 10 ns. From 20 ns on, it takes as long as a read of another row.
- **Steady random rows** (`policy.cpp`): at one read every 60 ns, half of the rows are still open when the next row is needed. At 70 ns it is 19%, and at 100 ns 4%.
- **Auto-precharge:** we saw none (0.0% of commands).

## Limits

- We do not know the rule. We know only that history matters. We did not test how fast it learns, or if it learns per bank or per row.
- In the pair test, all cases are slower at a delay of 500 ns (175-180 ns). The three cases agree, so it does not change the result. The cause is unknown.

## Figures

| Figure | Shows |
|---|---|
| [second-read-latency.pdf](second-read-latency.pdf) | latency of a second read against its delay after the first one, on an idle and on a busy channel |
| [activations-per-read.pdf](activations-per-read.pdf) | row activations per read, when one row gets several reads in sequence |

## Files

`./run.sh` repeats the test and the plots. The code and `plot.py` are in [hbm2e/3-row-policy](../../hbm2e/3-row-policy/README.md). The data is in `logs/latency.csv`, `logs/policy.csv`, `logs/adapt.csv`. The matching `.txt` files have the full output. `logs/run2/` is a second run.
