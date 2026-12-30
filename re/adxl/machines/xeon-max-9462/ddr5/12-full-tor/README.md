# DDR5: what do the counters show when a TOR is full?

**Answer:** the same as on HBM2e. The reject counters show **nothing** for writes, although about 30 requests wait at a full TOR. Full-line writes never use more than **26** entries. Other requests briefly bring the TOR to 30.

This is the same test as on HBM2e: [method and code](../../hbm2e/12-full-tor/README.md). The setup is in [ddr5/README.md](../README.md#controller-tests).

| Load on one CHA | TOR | Ingress queue | Requests/us | Rejected/us |
|---|---|---|---|---|
| 1 writer, WPQ not full | 1.5 | 0.1 | 10 | 0 |
| **4 writers, WPQ full** | **25.9** | **30** | 11 | **0** |
| 8 readers | 25.8 | 31 | 38-39 | 0.6-0.7 |
| 6 evictors | 4.0 | 0.2 | 106-114 | 0.2-1.4 |
| 4 writers and 1 evictor | 25.9 | 31 | 12 | 0 |

The table gives the share of time with at least N entries:

| Load | 26 | 27 | 28 | 30 |
|---|---|---|---|---|
| 4 writers, all requests | 95% | 0.06-0.15% | 0 | 0 |
| 8 readers, all requests | 84% | 0.09-0.11% | 0.001% | at most 0.0001% |
| 4 writers and 1 evictor, all requests | 95% | 0.04-0.05% | 0.007-0.010% | 0.003-0.004% |
| **any load, full-line writes only** | up to 95% | **0** | **0** | **0** |

- **The limit belongs to the CHA.** It does not depend on the memory behind it.
- Use the TOR and ingress occupancy to detect a full TOR, not the reject counters.

The limits of the [HBM2e test](../../hbm2e/12-full-tor/README.md) also apply here.

## Figures

| Figure | Shows |
|---|---|
| [tor-level.pdf](tor-level.pdf) | share of time with at least N requests in the TOR of one CHA, for four loads |

## Files

`./run.sh` repeats the test and the plots. The code and `plot.py` are in [hbm2e/12-full-tor](../../hbm2e/12-full-tor/README.md). The data is in `logs/rejects.csv`, `logs/levels.csv` and `logs/log.txt`. `logs/run2/` is a second run.
