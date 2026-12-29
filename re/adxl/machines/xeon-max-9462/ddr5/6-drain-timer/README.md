# DDR5: refresh and the drain timer

**Answer:** each bank is refreshed every **1.95 us**, twice as often as on HBM2e (3.90 us). Drains do not follow it: at low write rates, one starts about every 3.9 us.

Same test as on HBM2e: [method and code](../../hbm2e/6-drain-timer/README.md). Setup: [ddr5/README.md](../README.md#controller-tests).

- **Refresh:** single reads to one bank are slow every 1.95 us. The refresh counter gives 1.955 us, if each command refreshes one bank in every bank group of one rank (16 commands per round for 4 ranks). DDR5 has this mode, called same-bank refresh.
- **The refresh counter differs from HBM2e:** event `0x45` with umask `2` or `0x10`, instead of `4` or `0x20`.
- **Isolated writes** wait 2.1 us on average while reads are pending. That fits a drain every 3.9-4 us.
- **Without reads**, a write leaves the queue within about 0.07 us.

Data: `refresh-gaps.csv`, `residence.csv`, `plot.pdf`, `log.txt`. `run2/` is a second run.
