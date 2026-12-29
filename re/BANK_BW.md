# bank_bw: bank folding on the Intel Xeon CPU Max 9462

## Summary

- The test system has 512 DDR5 banks in each NUMA node.
- The timing test in `measure` finds only 256 banks.
- The BIOS address translation shows that all 512 banks are real.
- Two banks that differ only in the bank-address bit BA1 act as one bank. They share bandwidth and row activations.
- The most probable cause is the memory controller. Intel does not document this behavior.

## Test system

- CPU: Intel Xeon CPU Max 9462 in SNC4 mode. All tests use NUMA node 2.
- Memory: 16 × 64 GiB DDR5 RDIMM, 2Rx4, Samsung M321R8GA0BB0-CQK. Each channel has two DIMMs.
- One node has 2 channels × 2 subchannels × 2 DIMMs × 2 ranks × 32 banks = 512 banks (256 GiB).

## Background: bank folding

A bank holds one open row at a time. An access to a different row in the same bank must close the open row and open the new row. Different banks can do this work at the same time. This is bank-level parallelism.

The memory controller keeps tracking logic for each bank. IBM patent US 7,516,264 B2 describes "bank folding". In bank folding, two or more banks share one tracker. A request to one bank in the group makes the full group busy, also when the other bank is idle. The patent calls this state "false busy".

Folding does not remove capacity. Each bank stays addressable and holds data. Only the parallelism between the shared banks stops.

Timing tools find banks with slow address pairs (row conflicts). Folded banks also give slow pairs, so the tool puts them in one group. With two banks for each tracker, the tool reports half of the banks.

## The two maps

Both maps use the `bank_mapping.h` format. The DRAM address is the physical address minus 0x80000000 (the `offset` line).

| Bank-ID bit in `map512.txt` | Physical address bits (XOR) | DRAM field (from the BIOS) |
|---|---|---|
| 0 | 22 32 | BA0 |
| 1 | 23 33 | BA1 |
| 2 | 9 30 | Bank group bit 0 |
| 3 | 20 31 | Bank group bit 1 |
| 4 | 21 34 | Bank group bit 2 |
| 5 | 16 | Rank on the DIMM |
| 6 | 15 | DIMM slot |
| 7 | 6 | Chip select bit 0 (probably the subchannel) |
| 8 | 8 14 22 | Channel |

- `map512.txt`: one bank ID is one physical DRAM bank. Use this map for Rowhammer, error decoding and row identity.
- `map256.txt`: the same map without 23⊕33. One bank ID is one BA1 pair. Use this map for bandwidth, bank partitioning and timing channels.
- To convert a bank ID: `id256 = (id512 & 1) | ((id512 >> 2) << 1)`.

How we found the maps:

1. `measure -s 512` found 256 conflict groups. This is `map256.txt`.
2. A modified search found a ninth function, 23⊕33. This gives `map512.txt`.
3. The BIOS address translation (ACPI ADXL `_DSM`, Intel specification 338177) decoded 20,000 random node-2 addresses. Each of the 9 functions agrees with one DRAM field on every address. The BIOS names 512 different banks.
4. In all 256 groups, a flip of bit 23 changes only BA1. The row, column, bank group, rank, DIMM and channel stay the same.

The BIOS translation also gives the row and column bits:

- Row: bits 17–19, and bits 25 and higher.
- Column: bits 7, 10–14 and 24.
- Thus two lines that are 8 KB apart (bit 13) are usually in the same row.

## bank_bw

### What the tool does

`bank_bw` is one thread that accesses the DRAM banks you choose. In each bank it uses 256 lines, each in a different row. Thus each access is a row miss. With few banks, the row cycle of the banks sets the bandwidth. With many banks, the core or the bus sets it.

With more than one bank, the thread takes the banks in turn: 4, 5, 6, 7, 4, 5, ...

To let two threads compete, run the tool in two terminals. Each run takes a CPU that no other `bank_bw` uses.

Access modes (`-o`):

- `read`: load the line, then `clflushopt`. The next pass misses the cache again.
- `write`: 8-byte store, then `clwb`. The store reads the line first (RFO). Thus DRAM sees one read and one write for each line.
- `ntwrite`: one 64-byte non-temporal store (AVX-512 `vmovntdq`). DRAM sees only the write. Results in this document are from the older version, which wrote each line with 8 `movnti` stores.

Each pass touches each line one time. The two `mfence` instructions around the timed region are commented out in the code. All results in this document are from versions with `mfence`. Without it, short passes can show a bandwidth that is too high, mostly for `ntwrite`; use `-r 2048` to make the effect small. Before each pass, the tool loads one cached line in each huge page that it uses. This keeps the TLB filled and is not timed.

### Build and run

```
g++ -O2 -std=c++11 bank_bw.cpp -o bank_bw
./bank_bw -m map512.txt -l                                  # explain the bank numbers (no root necessary)
sudo numactl -N 2 -m 2 ./bank_bw -m map512.txt -b 0         # one bank, until Ctrl+C
sudo numactl -N 2 -m 2 ./bank_bw -m map512.txt -b 0,1,4-5   # more banks
sudo ./bank_bw.sh [bank] [read|write|ntwrite]               # the BA1 test with two processes
```

| Option | Meaning | Default |
|---|---|---|
| `-m FILE` | bank map | (required) |
| `-b BANKS` | banks, for example `0`, `4-7` or `0,1,8-9` | 0 |
| `-o OP` | `read`, `write` or `ntwrite` | read |
| `-p N` | run N passes, print the result and exit | run until Ctrl+C |
| `-i SEC` | time between prints | 1 |
| `-c CPU` | CPU | first allowed CPU without a `bank_bw` |
| `-r N` | rows for each bank | 256 |
| `-g GB` | huge-page memory to search for rows | 4 |
| `-R BITS` | physical row bits | `17-19,25-` (this system only) |

The tool must run as root, because it reads physical addresses from `/proc/self/pagemap`.

### Bank numbers in `map512.txt`

The two lowest bits of the bank number are BA0 (0x1) and BA1 (0x2). Thus the BA1 partner of bank 0 is bank 2, and the BA1 partner of bank 1 is bank 3.

## Results: one thread, more banks (node 2)

Non-temporal write, `map512.txt`, `-g 20 -r 2048`:

| Banks | Banks used | BA1 pairs used | GB/s | Ratio to bank 0 |
|---|---|---|---|---|
| 0 | 1 | 1 | 0.699 | 1× |
| 0,2 | 2 | 1 | 0.735 | **1.05×** |
| 0,1 | 2 | 2 | 1.337 | 1.91× |
| 4-7 | 4 | 2 | 1.447 | **2.07×** |
| 0,1,4,5 | 4 | 4 | 2.645 | **3.78×** |

Banks 4-7 and banks 0,1,4,5 are both four banks. The second set is 1.83× faster, because it uses four BA1 pairs and not two.

Each step in this table doubles the number of banks, but the last step multiplies it by four:

| Banks | GB/s | Gain | Address bit that the step adds |
|---|---|---|---|
| 0 | 0.699 | | |
| 0-1 | 1.336 | 1.91× | BA0 |
| 0-3 | 1.447 | **1.08×** | BA1 |
| 0-7 | 2.888 | 2.00× | bank group |
| 0-15 | 5.602 | 1.94× | bank group |
| 0-31 | 9.881 | 1.76× | bank group |
| 0-63 | 14.380 | 1.46× | rank |
| 0-127 | 13.645 | 0.95× | DIMM slot |
| 0-511 | 16.090 | 1.18× | subchannel and channel |

Two processes on banks 0-511 at the same time got approximately 14.1 GB/s each, 28.2 GB/s in total. Thus one core is the main limit of the 0-511 result.

## Results: two threads (node 2)

These results are from an earlier version of `bank_bw`, which ran two threads in one process. To repeat the same comparison, use `bank_bw.sh` or two terminals.

"Total GB/s" is the sum of the two threads. A ratio of approximately 2× shows two independent banks. A ratio of approximately 1× shows one bank, or two banks that act as one bank.

Read, `map512.txt`:

| Test | Bank 0: total GB/s | Ratio | Bank 0x1a5: total GB/s | Ratio |
|---|---|---|---|---|
| 1 thread | 1.064 (60 ns/line) | 1× | 1.092 | 1× |
| 2 threads, same bank | 1.112 | 1.05× | 1.145 | 1.05× |
| 2 threads, BA1 partner (bit 23) | 1.200 | **1.13×** | 1.245 | **1.14×** |
| 2 threads, BA0 partner (bit 32) | 2.185 | **2.05×** | 2.257 | **2.07×** |

Non-temporal write, `map512.txt`, bank 0:

| Test | Total GB/s | Ratio |
|---|---|---|
| 1 thread | 0.713 (90 ns/line) | 1× |
| 2 threads, same bank | 0.705 | 0.99× |
| 2 threads, BA1 partner | 0.757 | **1.06×** |
| 2 threads, BA0 partner | 1.338 | **1.88×** |

Read, `map256.txt`, bank 0 (this bank ID includes both BA1 halves):

| Test | Total GB/s | Ratio |
|---|---|---|
| 1 thread | 1.103 | 1× |
| 2 threads, same bank ID | 1.204 | 1.09× |
| 2 threads, rank partner (bit 16) | 2.358 | **2.14×** |

Banks 0x40 and 0x42 (a BA1 pair on the other DIMM) gave 1.198 GB/s total. This is the same result as bank 0.

An earlier test, `pair_bw`, used one thread and non-temporal writes on all 256 groups:

- BA1 pair: 1.04× to 1.06× in all 256 groups.
- Same-bank control: 0.99× to 1.00×.
- Rank control (bit 16): 1.95× to 1.98×.

### What the results show

- The BA0 partner gives 2×. The BA0 and BA1 partners are in the same bank group, rank, DIMM and channel. Thus the data bus, the bank group and the cores do not limit the test.
- The BA1 partner gives only 1.06× to 1.14×. Each thread loses approximately half of its bandwidth.
- One thread on `map256.txt` bank 0 uses rows in both BA1 halves. It gets 1.10 GB/s. This is the same as one physical bank. Thus one thread also cannot use the two halves in parallel.
- The one-thread test with more banks shows the same effect. Thus competition between threads or cores is not the cause. The number of BA1 pairs sets the bandwidth, not the number of banks.
- The BA1 pair is a little faster than one shared bank (1.20 against 1.11 GB/s for read). A small part of the row cycle may overlap between the two physical banks. This is a hypothesis.

## Interpretation and limits

- Each DRAM rank has 32 independent banks (Samsung datasheet). The BIOS shows that the controller sends a different BA1 value to the DRAM. Thus the serialization occurs before the DRAM, most probably in the memory controller.
- The data agrees with BA1 bank folding, as in FIG. 2 of the IBM patent: 32 banks for each rank and subchannel share 16 trackers. Intel does not publish this design.
- We did not test a system with one DIMM per channel. Thus we do not know if the folding depends on the number of DIMMs.

## References

1. M. A. Brittain et al., "Programmable bank/timer address folding in memory devices," US 7,516,264 B2, IBM, 2009. https://patents.google.com/patent/US7516264B2/en
2. Intel, "Memory Address Translation DSM Interface Specification," 338177-001, 2018. https://cdrdv2-public.intel.com/603354/338177-address-translate-dsm-specification-001.pdf
3. Samsung, "DDR5 16Gb B-die Registered DIMM" datasheet, rev. 1.1 (M321R8GA0BB0-CQK). https://www.ssd.group/wp-content/uploads/2022/10/DatasheetDDR5_16Gb_B_RDIMM_M321RxGAxBB0_Rev1.1.pdf
4. Intel, "Performance Differences for Open-Page / Close-Page Policy," user guide 826015, rev. 0.9, 2024. https://cdrdv2-public.intel.com/826015/826015_Perf_Diff_Open_Pg_Rev0-9.pdf
