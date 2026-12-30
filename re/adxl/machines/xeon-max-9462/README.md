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

Both directories use the same file names:

| File | Content |
|---|---|
| `map-bios.txt` | bank map from the BIOS (`adxl_check.py`): one ID is one physical bank |
| `map-timing.txt` | bank map from timing (`measure`): one ID is one group that behaves as a bank |
| `bios-answers.csv.gz` | BIOS answers for 20,000 random addresses |
| `pair-bandwidth.csv` | write bandwidth of 256 bank pairs (`pair_bw`) |
| `wpq-depth*.txt`, `wpq-depth*.csv` | depth of the write pending queue (`wpq_depth`), two runs |
| `wpq-watermark*.txt`, `wpq-watermark*.csv` | drain watermarks of the write pending queue (`wpq_watermark`), two runs |
| `1-read-latency/` to `9-bank-isolation/` | tests of the memory controller; the code is in `hbm2e/` |

[cha-map/](cha-map/README.md) shows which CHA (L3 slice) serves an address, and where the CHAs and cores are on the chip.

[full-line-writes/](full-line-writes/README.md) repeats all HBM2e tests and checks that their 512-bit stores cause no underfill reads or RFOs.
