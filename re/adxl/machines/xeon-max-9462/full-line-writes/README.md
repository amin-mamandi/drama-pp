# Full-line writes: are the experiments free of underfill reads and RFOs?

**Answer (HBM2e):** yes. The experiments write each 64-byte line with **one 512-bit store** (AVX-512 `vmovntdq zmm`). These stores cause no partial writes, no underfill reads and no RFOs. We repeated all nine tests, and the results are the same. We did not run DDR5 here yet.

- **Underfill read:** the memory controller reads a line from DRAM to complete a partial write.
- **RFO** (read for ownership): the core reads a line into its cache before it changes it.

Both add hidden reads to a write test.

## Which store did each program use before?

| Program | Store before | Store now |
|---|---|---|
| nine controller tests, `wpq_depth`, `wpq_watermark` | one 512-bit store | the same |
| `pair_bw`, `bank_bw` (`-o ntwrite`) | 8 x 8-byte `movnti` | **one 512-bit store** |

`bank_bw -o write` still uses a normal store on purpose, because it measures writes with an RFO.

## What does each kind of store cost? (`store-types/`)

One thread writes uncached random lines of one pseudo-channel. Values are per line:

| Store | DRAM reads | Underfill reads | Partial writes | RFO requests |
|---|---|---|---|---|
| **one 512-bit non-temporal** | 0.00 | **0.00** | 0.00 | 0.00 |
| 2 x 32 bytes, non-temporal | 0.00 | 0.00 | 0.00 | 0.00 |
| 8 x 8 bytes, non-temporal (whole line) | 0.00 | 0.00 | 0.00 | 0.00 |
| **1 x 8 bytes, non-temporal** (partial line) | 0.00 | **0.95** | 0.95 | 0.00 |
| 8-byte normal store, then flush | **1.00** | 0.01 | 0.00 | 1.00 |
| 64-byte normal store, then flush | 0.00 | 0.00 | 0.00 | 1.00 |

- **Only a line that is not completely written needs an underfill read.** The values near 1 vary by up to about 10%, because the test reads the counters one after the other.
- **Eight 8-byte stores that fill a line** cost the same as one 512-bit store here, because the core combines them. The older `pair_bw` and `bank_bw` results are therefore unlikely to contain underfill reads. The 512-bit store does not depend on this combining, so it is the safer choice.
- The 64-byte normal store asks for ownership, but does not read the data from DRAM.

Figures: [extra-operations.pdf](store-types/extra-operations.pdf) (this table) and [write-speed.pdf](store-types/write-speed.pdf) (the bandwidth of one thread).

## All nine experiments again (`hbm2e/`)

These are the counters for each complete program, from `logs/counters.csv`:

- **Partial writes: 0.000** per 1000 writes, in every test.
- **RFOs:** 0-4 per 1000 writes, and 19 in test 1. They probably come from normal program data, such as the arrays that store latencies. Test 1 stores the most latencies. The 512-bit store itself causes none (table above).
- **Underfill reads:** 1.4-1.6 million lines per second in all of HBM2e, in every test.

**The underfill reads are background activity.** `phases/` counts them in each phase of a test. The rate is the same while the program sleeps, and each one comes with one write. This looks like the controller checking its memory (patrol scrubbing), but we did not confirm the cause. It is about 0.025 million lines per second, or 1.6 MB/s, for each of the 64 pseudo-channels. That is too little to affect the tests.

The results match the first runs:

| Test | First run | This run |
|---|---|---|
| 1: p99 of reads, without and with 2 GB/s writes | 1158, 1754 ns | 1135, 1773 ns |
| 2: highest read queue level, 32 banks | 27 | 28 |
| 3: lines per activation, one row, every 75 / 100 ns | 39.6 / 2.05 | 39.2 / 2.06 |
| 4: mean latency of a row miss under 8 threads of row hits | 217 ns | 218 ns |
| 5: time between drains of B, without and with fast writes on A | 2.87, 1.03 us | 2.91, 1.05 us |
| 6: refresh of one bank | 3.90 us | 3.90 us |
| 7: burst size where level drains start | 61 | 61 |
| 8: banks with their own counter | 32 of 32 | 32 of 32 |
| 9: read bandwidth of bank 1, writer in bank 31 at 0.87 GB/s | 0.36 GB/s | 0.36 GB/s |

Each directory has the same files as in [`../hbm2e`](../hbm2e/common/README.md), plus the raw counters (`logs/counters-*.csv`).

## Repeat

```bash
./run.sh hbm2e        # about 5 minutes, no root
./run.sh hbm2e 1 9    # only tests 1 and 9
./run.sh ddr5         # the same on DDR5 (not run yet)
```

Each test runs two times. The first pass gives the results. It adds only counters that the tests do not use. The second pass counts underfill reads in the memory controllers. This shares counters with the test, so we keep only the underfill counts.

## Limits

- We changed `pair_bw` and `bank_bw` but did not run them again, because they need root. Their saved results are from the older stores.
