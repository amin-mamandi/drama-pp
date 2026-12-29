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
- **1 KiB rows:** 4 column bits x 64 B lines, according to the BIOS. Not confirmed by timing.

## Repeat

From the `adxl` directory:

```bash
D=machines/xeon-max-9462/hbm2e

# Check both maps with the saved BIOS answers (no root)
./adxl_check.py -l $D/bios-answers.csv.gz -m $D/map-bios.txt -m $D/map-timing.txt

# Ask the BIOS again
make load
sudo ./adxl_check.py -N 4 -s $D/bios-answers.csv.gz -w $D/map-bios.txt
make unload

# Measure the pairs that differ only in bit 17 (needs 7 GiB of 2 MiB hugepages on node 4)
make pair_bw
sudo numactl -N 0 -m 4 build/pair_bw -P $D/map-bios.txt -x 17 -C 12,18 -R 21 -g 7 -c 4 -o $D/pair-bandwidth.csv
```
