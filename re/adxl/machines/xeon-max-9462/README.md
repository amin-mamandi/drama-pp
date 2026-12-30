# Intel Xeon CPU Max 9462

| | [DDR5](ddr5/README.md) | [HBM2e](hbm2e/README.md) |
|---|---|---|
| NUMA nodes | 0-3 | 4-7 (no CPUs) |
| Tested node | 2 | 4 |
| Capacity per node | 256 GiB | 16 GiB |
| Banks named by the BIOS | 512 | 512 |
| Banks separated by timing | **256** | **512** |
| Write bandwidth of two banks that differ in the upper bank bit | 1.05x one bank | 1.98x one bank |
| Write pending queue per pseudo-channel | 40 entries | 64 entries |
| Write drain starts at | 23 entries | 55 entries |
| Page policy | open page, adaptive idle timer | open page, fixed idle timer |
| Row size | 8 KiB | 1 KiB (BIOS only) |

On DDR5, pairs of banks behave almost as one bank. On HBM2e, the tested pairs are independent. [RESULTS.md](RESULTS.md) explains the measurements and the reasoning.

## Figures of the chip

Each figure fits one column of a two-column paper. The details and sources are in [diagrams/](diagrams/README.md).

| Figure | Shows |
|---|---|
| [chip.pdf](diagrams/chip.pdf) | the mesh with cores and CHAs, the four SNC clusters and their memories |
| [datapath.pdf](diagrams/datapath.pdf) | the path of a read and a write from a core to an HBM2e bank, with all measured queue sizes |
| [hbm-node.pdf](diagrams/hbm-node.pdf) | one HBM2e node, from the controllers to the banks |
| [address-map.pdf](diagrams/address-map.pdf) | which address bits select the channel, bank and row on HBM2e |
| [full-write-queue.pdf](diagrams/full-write-queue.pdf) | why one flooded bank delays the L3 hits of another core |
| [wpq-depth-queue-level.pdf](wpq-depth-queue-level.pdf), [wpq-depth-burst-time.pdf](wpq-depth-burst-time.pdf) | the write queue depth of DDR5 (40) and HBM2e (64), and the time to send bursts |

## Layout

Every test directory has the same layout. All measured data is in `logs/`:

```
<test>/
  run.sh      builds and runs the test, then plots
  *.cpp, *.h  the code (for DDR5: in hbm2e/<test>/)
  plot.py     draws the figures from logs/ (for DDR5: in hbm2e/<test>/)
  *.pdf       the figures, one plot in each file
  README.md   setup, method, results and reasoning
  logs/       CSV data and full output; logs/run2/ is a second run
```

`./plot-all.sh` draws all figures again from the saved data. It does not measure.

Both memory directories use the same file names:

| File | Content |
|---|---|
| `logs/map-bios.txt` | bank map from the BIOS (`adxl_check.py`): one ID is one physical bank |
| `logs/map-timing.txt` | bank map from timing (`measure`): one ID is one group that behaves as a bank |
| `logs/bios-answers.csv.gz` | BIOS answers for 20,000 random addresses |
| `logs/pair-bandwidth.csv` | write bandwidth of 256 bank pairs (`pair_bw`) |
| `logs/wpq-depth*.txt`, `logs/wpq-depth*.csv` | depth of the write pending queue (`wpq_depth`), two runs |
| `logs/wpq-watermark*.txt`, `logs/wpq-watermark*.csv` | drain watermarks of the write pending queue (`wpq_watermark`), two runs |
| `1-read-latency/` to `13-l3-hit-wait/` (HBM2e: to `18-how-fast/`) | tests of the memory controller. The code is in `hbm2e/` |

[cha-map/](cha-map/README.md) shows which CHA (L3 slice) serves an address, and where the CHAs and cores are on the chip.

[full-line-writes/](full-line-writes/README.md) repeats all HBM2e tests and checks that their 512-bit stores cause no underfill reads or RFOs.
