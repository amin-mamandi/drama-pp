# Xeon Max 9462: HBM2e

- **Memory:** 4 x 16 GiB HBM2e in flat mode. Each stack is one NUMA node without CPUs.
- **Tested:** node 4 (`0x4080000000-0x447fffffff`). The maps are not verified on nodes 5-7.

## Address layout

Apply these to `physical address - 0x80000000`.

| Function (XOR of bits) | BIOS field | Meaning |
|---|---|---|
| 9 ^ 15 ^ 23, 10 ^ 16 ^ 24 | `MemoryControllerId` | memory controller |
| 8 ^ 14 ^ 22 | `ChannelId` | channel |
| 6 | `ChipSelect` bit 0 | probably the pseudo-channel |
| 18 | `ChipSelect` bit 1, `ChipId` | probably the stack ID |
| 12, 14 | `BankGroup` bits 0-1 | bank group |
| 15, 17 | `Bank` bits 0-1 | bank |
| 7, 11, 13, 16 | `Column` | column |
| 19 and up | `Row` | row |

## Results

- **512 physical banks:** 4 controllers x 2 channels x 2 pseudo-channels x 2 stack IDs x 16 banks.
- **512 banks by timing:** `map-timing.txt` and `map-bios.txt` contain the same 9 functions.
- **The tested pairs are independent:** writing to two banks that differ only in the upper bank bit (17) gives about 1.98x the bandwidth of one, in all 256 pairs. The same test on DDR5 gives 1.05x.
- **64-entry write pending queue** per pseudo-channel: with one bank flooded, the occupancy counter reaches 64 entries and never 65 (`wpq-depth.txt`). Buffers in front of the queue take roughly 300 more writes before a core stalls.
- **Write drain marks, estimated:** high 55 entries (test 7), low about 45 entries (estimate). At low write rates, the queue instead drains to nearly empty about every 4.3 us. See [RESULTS.md](../RESULTS.md), section 4.
- **1 KiB rows:** 4 column bits x 64 B lines, according to the BIOS. Not confirmed by timing.

## Files

| File | Content |
|---|---|
| `map-bios.txt`, `map-timing.txt` | the bank map, from the BIOS and from timing |
| `bios-answers.csv.gz` | BIOS answers for 20,000 random addresses |
| `bios-check.txt` | address layout, and the check of both maps |
| `pair-bandwidth.csv` | write bandwidth of 256 bank pairs |
| `wpq-depth.txt`, `wpq-depth.csv` | write pending queue test |
| `wpq-depth-run2.txt`, `wpq-depth-run2.csv` | second run of the same test |
| `wpq-watermark.txt`, `wpq-watermark.csv` | write drain test with 14 readers |
| `wpq-watermark-run2.txt`, `wpq-watermark-run2.csv` | the same test on another pseudo-channel, with 8, 11 and 14 readers |
| `wpq-watermark.pdf` | plot of the second run, made with `wpq_watermark_plot.py` |
| `1-read-latency/` to `10-core-to-wpq/` | tests of the memory controller and the path to it, each with README, data and plot |
| `common/` | [overview](common/README.md), shared code and run script of these nine tests |
| `run.sh` | repeats the bank, bandwidth and write queue tests |

The programs are shared with DDR5, so their source is in the [`adxl`](../../../README.md) directory: `adxl_check.py`, `adxl_xlate.c`, `pair_bw.cpp`, `wpq_depth.cpp`, `wpq_watermark.cpp` and `wpq_watermark_summary.py`.

## Repeat

```bash
./run.sh              # all tests on node 4 (asks for sudo)
./run.sh wpq          # only the write queue depth (no root)
./run.sh watermark    # only the write drain test (no root)
./run.sh -n 5 bios    # check the maps on another HBM node
```

New results go to `logs/<date-time>-node<N>/`. The bandwidth test needs 7 GiB of free 2 MiB hugepages on the node, and the queue tests need 4 GiB, reserved or transparent. The queue tests were made while another user had a job on the machine, but that job did not use HBM.

To check the maps with the saved BIOS answers, without root, run this from the `adxl` directory:

```bash
D=machines/xeon-max-9462/hbm2e
./adxl_check.py -l $D/bios-answers.csv.gz -m $D/map-bios.txt -m $D/map-timing.txt
```
