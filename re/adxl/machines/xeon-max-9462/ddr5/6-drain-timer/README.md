# DDR5: refresh and the drain timer

**Answer:** the controller refreshes each bank every **1.95 us**, twice as often as on HBM2e (3.90 us). Drains do not follow it: at low write rates, one starts about every 3.9 us.

This is the same test as on HBM2e: [method and code](../../hbm2e/6-drain-timer/README.md). The setup is in [ddr5/README.md](../README.md#controller-tests).

- **Refresh:** single reads to one bank are slow every 1.95 us. The refresh counter gives 1.955 us, if each command refreshes one bank in every bank group of one rank. This is 16 commands per round for 4 ranks. DDR5 has this mode, called same-bank refresh.
- **The refresh counter differs from HBM2e:** it is event `0x45` with umask `2` or `0x10`, instead of `4` or `0x20`.
- **Isolated writes** wait 2.1 us on average while reads are pending. That fits a drain every 3.9-4 us.
- **Without reads**, a write leaves the queue within about 0.07 us.

## Figures

| Figure | Shows |
|---|---|
| [refresh-interval.pdf](refresh-interval.pdf) | time between slow reads of one bank, and the interval from the refresh counter |
| [write-wait.pdf](write-wait.pdf) | average time that a write waits in the queue, against the time between writes |

## Files

`./run.sh` repeats the test and the plots. The code and `plot.py` are in [hbm2e/6-drain-timer](../../hbm2e/6-drain-timer/README.md). The data is in `logs/refresh-gaps.csv`, `logs/residence.csv`, `logs/log.txt`. `logs/run2/` is a second run.
