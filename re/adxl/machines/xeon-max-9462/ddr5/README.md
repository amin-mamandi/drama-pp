# Xeon Max 9462: DDR5

- **Memory:** 16 x 64 GiB DDR5 RDIMM, 2Rx4, Samsung M321R8GA0BB0-CQK, two DIMMs per channel
- **Tested:** node 2 (`0x8880000000-0xc87fffffff`). The maps are not fully verified on nodes 0, 1 and 3.

## Address layout

Apply these to `physical address - 0x80000000`.

| Function (XOR of bits) | BIOS field | Meaning |
|---|---|---|
| 8 ^ 14 ^ 22 | `ChannelId` | channel |
| 6 | `ChipSelect` bit 0 | probably the sub-channel |
| 15 | `DimmSlotId` | DIMM |
| 16 | `DimmRankId` | rank |
| 9 ^ 30, 20 ^ 31, 21 ^ 34 | `BankGroup` bits 0-2 | bank group |
| 22 ^ 32 | `Bank` bit 0 | BA0 |
| 23 ^ 33 | `Bank` bit 1 | BA1, **missing from the timing map** |
| 7, 10-14, 24 | `Column` | column |
| 17-19, 25 and up | `Row` | row |

## Results

- **512 physical banks:** 2 channels x 2 sub-channels x 2 DIMMs x 2 ranks x 32 banks.
- **256 banks by timing:** two banks that differ only in BA1 behave almost as one. Writing to both gives about 1.05x the bandwidth of one, in all 256 pairs. Independent banks give about 2x. The likely cause is the memory controller, but Intel does not document it.
- **40-entry write pending queue** per sub-channel: with one bank flooded, the occupancy counter reaches 40 entries and never 41, in two runs (`wpq-depth.txt`, `wpq-depth-run2.txt`). Another user had a job on the machine, which adds noise to the timing part but cannot raise the limit.
- **8 KiB rows:** 7 column bits x 64 B lines. Timing confirms it, by flipping one address bit at a time (`row-size-test.txt`).
- **`row_size` is misleading here:** it reports 4 KiB, because its default 2 MiB window cannot reach column bit 24.

## Which map to use

- `map-bios.txt` (512 IDs) for the exact physical bank, such as Rowhammer or error analysis
- `map-timing.txt` (256 IDs) for bandwidth, bank partitioning and timing

## Repeat

From the `adxl` directory:

```bash
D=machines/xeon-max-9462/ddr5

# Check both maps with the saved BIOS answers (no root)
./adxl_check.py -l $D/bios-answers.csv.gz -m $D/map-bios.txt -m $D/map-timing.txt

# Ask the BIOS again
make load
sudo ./adxl_check.py -N 2 -s $D/bios-answers.csv.gz -w $D/map-bios.txt
make unload

# Measure the pairs that differ only in BA1 (needs 160 GiB of hugepages on node 2)
make pair_bw
sudo numactl -N 2 -m 2 build/pair_bw -P $D/map-bios.txt -c 16 -g 160 -o $D/pair-bandwidth.csv

# Measure the write pending queue (no root)
make wpq_depth
numactl -N 2 -m 2 build/wpq_depth -u uncore_imc -F 8,9,20 -c 16 -g 16 -o $D/wpq-depth.csv | tee $D/wpq-depth.txt
```
