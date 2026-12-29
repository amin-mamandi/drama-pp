# Intel Xeon CPU Max 9462

- **Memory:** 16 x 64 GiB DDR5 RDIMM, 2Rx4, Samsung M321R8GA0BB0-CQK, two DIMMs per channel, plus 64 GiB HBM2e
- **NUMA:** 8 nodes. Nodes 0-3 are DDR5 with CPUs. Nodes 4-7 are HBM only.
- **Tested:** node 2 only (`0x8880000000-0xc87fffffff`). The maps below are not verified on other nodes.

## Address layout of node 2

Apply these to `physical address - 0x80000000`.

| Function (XOR of bits) | BIOS field | Meaning |
|---|---|---|
| 8 ^ 14 ^ 22 | `ChannelId` | channel |
| 6 | `ChipSelect` bit 0 | probably the sub-channel |
| 15 | `DimmSlotId` | DIMM |
| 16 | `DimmRankId` | rank |
| 9 ^ 30, 20 ^ 31, 21 ^ 34 | `BankGroup` bits 0-2 | bank group |
| 22 ^ 32 | `Bank` bit 0 | BA0 |
| 23 ^ 33 | `Bank` bit 1 | BA1 |
| 7, 10-14, 24 | `Column` | column |
| 17-19, 25 and up | `Row` | row |

## Main results

- **512 physical banks:** 2 channels x 2 sub-channels x 2 DIMMs x 2 ranks x 32 banks.
- **256 banks by timing:** two banks that differ only in BA1 (23 ^ 33) behave almost as one. Together they give 1.13x the read bandwidth of one bank. A BA0 pair gives 2.05x. The likely cause is the memory controller, but Intel does not document it. See [BANK_BW.md](BANK_BW.md).
- **8 KiB rows:** 7 column bits x 64 B lines. Flipping one bit at a time confirms this by timing ([ninth log](logs/2026-12-29-ninth.txt)).
- **`row_size` is misleading here:** it reports 4 KiB, because its default 2 MiB window cannot reach column bit 24.

## Which map to use

| Map | One ID is | Use it for |
|---|---|---|
| `map512.txt` | one physical bank | Rowhammer, error analysis |
| `map256.txt` | one BA1 pair | bandwidth, bank partitioning, timing |

## Files

| File | Content |
|---|---|
| `map256.txt`, `map512.txt` | the two maps |
| `decode-node2.csv.gz` | BIOS answers for 20,000 random addresses |
| `pair_bw.csv` | write bandwidth of all 256 BA1 pairs |
| `BANK_BW.md` | bandwidth method and results |
| `logs/` | tool output and machine information |

Repeat the map checks without root, from the `adxl` directory:

```bash
./adxl_check.py -l machines/xeon-max-9462/decode-node2.csv.gz \
    -m machines/xeon-max-9462/map256.txt -m machines/xeon-max-9462/map512.txt
```
