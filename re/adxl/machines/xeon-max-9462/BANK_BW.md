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

Each thread accesses 256 lines of one bank. Each line is in a different row. Thus each access is a row miss, and the row cycle of the bank sets the bandwidth.

Access modes (`-o`):

- `read`: load the line, then `clflushopt`. The next pass misses the cache again.
- `write`: 8-byte store, then `clwb`. The store reads the line first (RFO). Thus DRAM sees one read and one write for each line.
- `ntwrite`: full-line non-temporal store (`movnti`). DRAM sees only the write.

Each pass touches each line one time. Each pass ends with `mfence` in the timed region.

TLB warmup: before each pass, each thread loads one line in each huge page that it uses. This line is in a different bank group from the measured banks. The line stays in the cache. Thus after the first pass, the warmup causes no DRAM access.

Thread options:

| Option | Threads | Thread 1 uses |
|---|---|---|
| (none) | 1 | — |
| `-s` | 2 | the same bank as thread 0, different rows |
| `-b B` | 2 | bank B |
| `-x BIT` | 2 | the bank that a flip of physical bit BIT gives |

### Build and run

```
g++ -O2 -std=c++11 -pthread bank_bw.cpp -o bank_bw
./bank_bw -m map512.txt -l                     # show the map (no root necessary)
sudo ./bank_bw.sh                              # map512.txt, bank 0, read, other bit 32
sudo ./bank_bw.sh map512.txt 0 ntwrite
sudo ./bank_bw.sh map256.txt 0 read 16
sudo numactl -N 2 -m 2 ./bank_bw -m map512.txt -a 0x40 -b 0x42
```

`bank_bw.sh` runs four tests: one thread, two threads on the same bank, two threads on the bit-23 partner (BA1), and two threads on one other partner bit.

Notes:

- The tool must run as root. It reads physical addresses from `/proc/self/pagemap`.
- It uses 4 GB of huge pages (`-g`).
- Defaults: CPUs 16 and 17 (node 2), 256 rows for each thread (`-n`), 10,000 passes (`-p`).
- The default row bits (`-R 17-19,25-`) are correct for this system only. Use `-R` on a different system.

### How to read the output

Divide the total GB/s by the one-thread GB/s.

- Approximately 2×: two independent banks.
- Approximately 1×: one bank, or two banks that act as one bank.

## Results (node 2)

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
