# Hidden counters of the DDR5 controller

**Answer:** the codes found on HBM2e also work on `uncore_imc`, with one exception (refresh).

Same test as on HBM2e: [method and code](../../hbm2e/8-hidden-counters/README.md). Setup: [ddr5/README.md](../README.md#controller-tests).

The list is in the [HBM2e page](../../hbm2e/8-hidden-counters/README.md). "PCH" there means the sub-channel here. What differs on DDR5:

| Event | On DDR5 |
|---|---|
| `0xb0`, `0xb2`, `0xb4`, `0xb6` | reads per bank, one event **per rank** (address bits 15 and 16: DIMM, rank). Add 1 for the second sub-channel, and 8 for writes. |
| umask `0x40 + bank` (`0x80 + bank` for the second sub-channel) | bank from 0 to 31: bank group x 4 + bank |
| umask `0x60 + group`, `0x68` | a bank group, a whole rank (`0xa0 + group`, `0xa8` for the second sub-channel) |
| `0x45` | refresh is umask `2` and `0x10`, not `4` and `0x20` |
| all command events | one command per 64-byte line, not two |

Checks, in both runs:

- **Per bank:** each of the 32 tested banks has its own counter, with 97-101% of the commands. Tested for reads on both sub-channels and for writes on the first.
- **Drain split, activations, queue levels:** the sums match the documented counters within about 1%.

**Useful for BA1 pairs.** Timing cannot separate two banks that differ only in BA1. These counters can. The tests here use them to keep "one bank" to one physical bank.

**Limits:** 32 of the 128 banks of a sub-channel are tested. Writes on the second sub-channel are not checked per bank.

## Figures

| Figure | Shows |
|---|---|
| [per-bank-counters.pdf](per-bank-counters.pdf) | share of the commands of one bank that its hidden counter sees, for 32 banks |
| [level-counters.pdf](level-counters.pdf) | hidden queue level counters against the documented counter |

## Files

`./run.sh` repeats the test and the plots. The code and `plot.py` are in [hbm2e/8-hidden-counters](../../hbm2e/8-hidden-counters/README.md). Data: `logs/per-bank.csv`, `logs/per-bank-pch1.csv`, `logs/levels.csv`, `logs/log.txt`. `logs/run2/` is a second run.
