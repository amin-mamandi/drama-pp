# Hidden counters of the HBM2e controller

These event codes work on the `uncore_hbm` counters of the Xeon Max 9462 but are **not in Intel's event list** for this CPU. The meanings come from our tests. The setup is in [common/README.md](../common/README.md).

Example: `perf stat -a -e uncore_hbm_4/event=0x50,umask=0x1/ sleep 1`

## Verified

We checked each meaning against a documented counter or a load with a known effect. PCH is the pseudo-channel.

| Event | Umask, PCH0 | Umask, PCH1 | Counts | Check |
|---|---|---|---|---|
| `0xb0`, `0xb2` (PCH0), `0xb1`, `0xb3` (PCH1) | `0x40 + bank` | `0x80 + bank` | **read commands of one bank** | 32 of 32 banks on both PCHs |
| `0xb8`, `0xba` (PCH0), `0xb9`, `0xbb` (PCH1) | `0x40 + bank` | `0x80 + bank` | **write commands of one bank** | 32 of 32 banks on PCH0. On PCH1 we saw only one code react |
| `0x04` | `1`, `2` | `0x10`, `0x20` | reads **outside**, **inside** a forced drain | sum = all reads |
| `0x04` | `4`, `8` | `0x40`, `0x80` | writes **outside**, **inside** a forced drain | sum = all writes |
| `0x07` | `1`, `4`, `8` | `0x10`, `0x40`, `0x80` | commands in normal mode, level drain, age drain | drain modes = reads + writes inside drains of `0x04` |
| `0x50` | `1`, `2` | `4`, `0x80` | drains started by age, by queue level | test 7 |
| `0x52` | `2` | `1` | cycles in a forced drain | nonzero only with drains |
| `0x14` | `1`, `2`, `4`, `8` | `0x10`-`0x80` | writes by age class | test 7 |
| `0x02` | `1`, `2` | `0x10`, `0x20` | row activations for reads, for writes | sum = all activations under load. On an idle channel, most activations for reads count under umask `8` instead, so use `0xff` there |
| `0x12` (PCH0), `0x15` (PCH1) | `1`, `2`, `4` ... `0x20` | same | cycles with at least 1, 2, 4 ... 32 reads in the queue | equals the occupancy counter with a threshold |
| `0x22` | `1`, `2`, `4` ... `0x40` | not found | the same for writes, up to 64 | equals the occupancy counter with a threshold |
| `0x45` | `4` | `0x20` | refresh commands | test 6 |

**Bank number** for the per-bank counters: `bank group x 4 + bank`, with the BIOS fields.

- Bank group = address bits 14, 12. Bank = address bits 17, 15.
- The first event of each pair is for address bit 18 = 0, the second for bit 18 = 1 (stack ID).
- `0x60 + group` (PCH0) or `0xa0 + group` (PCH1) counts a whole bank group. `0x68` or `0xa8` counts all 16 banks.

## Probable

| Event | Umask, PCH0 | Umask, PCH1 | Probably counts | Reason |
|---|---|---|---|---|
| `0x27`, `0x26` | `1`, `2`, `4` | `8`, `0x10`, `0x20` | write, read commands by priority class | sums are exact. Write class 2 starts at the last age limit (test 7). The rule for class 3 is unknown |
| `0x51` | as `0x50` | as `0x50` | ends of drains | same rate as the starts |
| `0x11`, `0x21` | `1` | `2` | cycles with a non-empty read, write queue | same values as `0x12`, `0x22` at level 1 |

## React, but meaning unknown

`0x13`, `0x1b`, `0x1c`, `0x29`, `0x2a`, `0x2b`, `0x55`, `0x56`, `0x57`. For example, `0x29` and `0x2a` have four umasks that react to drains, and `0x1c` umask `2` counts mostly when the queue is nearly full. The values under each load are in `../7-write-priority/logs/scan.csv` (load on PCH0) and `logs/scan-pch1.csv` (load on PCH1).

## What this confirms

- **The BIOS map is right about the banks.** The hardware counts each of the 32 banks separately, with the bank numbers that the BIOS reports. This is a third source next to the BIOS and timing.
- **Both pseudo-channels drain together.** `0x50` shows equal numbers of drains for both, even if only one gets writes. This supports test 5.

## Limits

- Intel can change or remove undocumented events. They may mean something else on another CPU.
- The scan covers event codes `0x00`-`0xfe` with one umask bit at a time. We searched for codes that need several bits only in `0xb0`-`0xbf`.
- This page is about HBM2e. Most codes also work on DDR5, with some differences: [DDR5 page](../../ddr5/8-hidden-counters/README.md).

## Figures

| Figure | Shows |
|---|---|
| [per-bank-counters.pdf](per-bank-counters.pdf) | share of the commands of one bank that its hidden counter sees, for 32 banks |
| [level-counters.pdf](level-counters.pdf) | hidden queue level counters against the documented counter |

## Files

| File | Content |
|---|---|
| `run.sh` | builds and runs this test, then plots |
| `test.cpp`, `plot.py`, `logs/log.txt` | the checks, their plots and output |
| `logs/per-bank.csv`, `logs/per-bank-pch1.csv` | codes that react to each bank |
| `logs/levels.csv` | queue levels from both counters |
| `logs/run2/` | data of a second, identical run |
