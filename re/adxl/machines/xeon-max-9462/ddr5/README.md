# Xeon Max 9462: DDR5

- **Memory:** 16 x 64 GiB DDR5 RDIMM, 2Rx4, Samsung M321R8GA0BB0-CQK, two DIMMs per channel
- **Tested:** node 2 (`0x8880000000-0xc87fffffff`). We did not fully verify the maps on nodes 0, 1 and 3.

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
- **40-entry write pending queue** per sub-channel: with one bank flooded, the occupancy counter reaches 40 entries and never 41, in two runs (`logs/wpq-depth.txt`, `logs/wpq-depth-run2.txt`). Another user had a job on the machine, which adds noise to the timing part but cannot raise the limit.
- **8 KiB rows:** 7 column bits x 64 B lines. A timing test that changes one address bit at a time confirms it (`logs/row-size-test.txt`).
- **`row_size` is misleading here:** it reports 4 KiB, because its default 2 MiB window cannot reach column bit 24.

## Controller tests

We repeated tests 1 to 13 from HBM2e on DDR5 on 2026-12-29 and 2026-12-30:

| Test | DDR5 | HBM2e |
|---|---|---|
| [1-read-latency](1-read-latency/README.md): p99 of reads, without and with 2 GB/s writes | 847, 1254 ns | 1158, 1754 ns |
| [2-read-queue-depth](2-read-queue-depth/README.md) | 35 entries | 35 entries |
| [3-row-policy](3-row-policy/README.md) | open page, idle timer **adapts** | open page, fixed idle timer (80-110 ns) |
| [4-row-hit-priority](4-row-hit-priority/README.md): delay of a row miss | about 60 ns | about 75 ns |
| [5-channel-coupling](5-channel-coupling/README.md): both sub-channels drain together | yes | yes |
| [6-drain-timer](6-drain-timer/README.md): refresh of one bank | every **1.95 us** | every 3.90 us |
| [7-write-priority](7-write-priority/README.md): drain starts at | **23** of 40 entries | 55 of 64 entries |
| 7: write age classes change at | 1.4, 1.6, 2.0 us | 1.9, 2.4, 2.8 us |
| [8-hidden-counters](8-hidden-counters/README.md) | same codes, except refresh | see its page |
| [9-bank-isolation](9-bank-isolation/README.md): reads left in other banks, one-bank writer | **25%** at 0.69 GB/s | 36-41% at about 0.9 GB/s |
| [10-core-to-wpq](10-core-to-wpq/README.md): L3 hits of another core, one-bank writer | 446 to **15** reads/us | 454 to 16 reads/us |
| 10: TOR entries for writes, per CHA | 26 | 26 |
| [11-wpq-hits](11-wpq-hits/README.md): a second write merges for | about 1 us | about 2 us |
| 11: read of a waiting line | sends the full read | sends half of the read |
| [12-full-tor](12-full-tor/README.md): rejects at a full TOR | none | none |
| [13-l3-hit-wait](13-l3-hit-wait/README.md): L3 hit latency with 1 / 4 writers, one CHA | 0.68 / 2.6-2.9 us | 0.45 / 1.8 us |

**Setup:**

- 8 GiB (tests 10, 12 and 13: 7 GiB) in 2 MiB pages on **node 0** (the bank and queue-depth tests above used node 2), with CPUs of node 0.
- The tests ran on an idle machine. Other programs used 0.01-0.26 GB/s of the tested channel.
- Each run uses 32 of the 128 banks of a sub-channel, in both DIMMs and both ranks. Per-bank counters keep the rows of the main bank in one physical bank, because timing cannot separate BA1 pairs.
- DDR5 and HBM2e share the code in [hbm2e/common](../hbm2e/common/README.md).

```bash
# from the xeon-max-9462 directory, no root, about 4 minutes for all tests
MEM=ddr5 hbm2e/common/run.sh          # data goes to ddr5/<test>/logs/, figures to ddr5/<test>/
MEM=ddr5 hbm2e/common/run.sh 7 9      # only tests 7 and 9
```

`logs/wpq-watermark.txt`, `logs/wpq-watermark.csv` and `-run2` are the write drain sweep (14 and 8 readers): [queue level](wpq-watermark-queue-level.pdf), [time between drains](wpq-watermark-drain-period.pdf), [drain marks](wpq-watermark-drain-marks.pdf). Its automatic summary finds no marks on DDR5, because the queue overshoots the high mark. Use test 7 instead.

## Which map to use

- Use `logs/map-bios.txt` (512 IDs) when you need the exact physical bank, such as for Rowhammer or error analysis.
- Use `logs/map-timing.txt` (256 IDs) for bandwidth, bank partitioning and timing.

## Repeat

From the `adxl` directory:

```bash
D=machines/xeon-max-9462/ddr5

# Check both maps with the saved BIOS answers (no root)
./adxl_check.py -l $D/logs/bios-answers.csv.gz -m $D/logs/map-bios.txt -m $D/logs/map-timing.txt

# Ask the BIOS again
make load
sudo ./adxl_check.py -N 2 -s $D/logs/bios-answers.csv.gz -w $D/logs/map-bios.txt
make unload

# Measure the pairs that differ only in BA1 (needs 160 GiB of hugepages on node 2)
make pair_bw
sudo numactl -N 2 -m 2 build/pair_bw -P $D/logs/map-bios.txt -c 16 -g 160 -o $D/logs/pair-bandwidth.csv

# Measure the write pending queue (no root)
make wpq_depth
numactl -N 2 -m 2 build/wpq_depth -u uncore_imc -F 8,9,20 -c 16 -g 16 -o $D/logs/wpq-depth.csv | tee $D/logs/wpq-depth.txt
```
