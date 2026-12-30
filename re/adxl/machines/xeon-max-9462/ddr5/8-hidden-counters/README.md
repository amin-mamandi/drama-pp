# Hidden counters of the DDR5 controller

**Answer:** the codes that we found on HBM2e also work on `uncore_imc`, with one exception (refresh).

This is the same test as on HBM2e: [method and code](../../hbm2e/8-hidden-counters/README.md). The setup is in [ddr5/README.md](../README.md#controller-tests).

The list is in the [HBM2e page](../../hbm2e/8-hidden-counters/README.md). "PCH" there means the sub-channel here. These events differ on DDR5:

| Event | On DDR5 |
|---|---|
| `0xb0`, `0xb2`, `0xb4`, `0xb6` | reads per bank, one event **per rank** (address bits 15 and 16: DIMM, rank). Add 1 for the second sub-channel, and 8 for writes. |
| umask `0x40 + bank` (`0x80 + bank` for the second sub-channel) | bank from 0 to 31: bank group x 4 + bank |
| umask `0x60 + group`, `0x68` | a bank group, a whole rank (`0xa0 + group`, `0xa8` for the second sub-channel) |
| `0x45` | refresh is umask `2` and `0x10`, not `4` and `0x20` |
| all command events | one command per 64-byte line, not two |

We checked these points in both runs:

- **Per bank:** each of the 32 tested banks has its own counter, with 97-101% of the commands. We tested reads on both sub-channels, and writes on the first.
- **Drain split, activations, queue levels:** the sums match the documented counters within about 1%.

**Use for BA1 pairs.** Timing cannot separate two banks that differ only in BA1. These counters can. The tests here use them to keep "one bank" to one physical bank.

**Limits:** we tested 32 of the 128 banks of a sub-channel. We did not check writes on the second sub-channel per bank.

## Figures

| Figure | Shows |
|---|---|
| [per-bank-counters.pdf](per-bank-counters.pdf) | share of the commands of one bank that its hidden counter sees, for 32 banks |
| [level-counters.pdf](level-counters.pdf) | hidden queue level counters against the documented counter |

## Files

`./run.sh` repeats the test and the plots. The code and `plot.py` are in [hbm2e/8-hidden-counters](../../hbm2e/8-hidden-counters/README.md). The data is in `logs/per-bank.csv`, `logs/per-bank-pch1.csv`, `logs/levels.csv`, `logs/log.txt`. `logs/run2/` is a second run.
