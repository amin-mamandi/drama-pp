# adxl: get the DRAM address map from the BIOS

`measure` finds DRAM banks by timing. This tool asks the BIOS instead. On servers that support it, you can:

- recover the bank, row and column functions without any timing
- check a map that `measure` produced
- translate any physical address to its channel, DIMM, bank, row and column

It needs root and a BIOS with **ADXL**. Mostly Intel Xeon servers have this BIOS function.

## Quick start

```bash
# 1. Does this BIOS support ADXL? A line ending in \_SB_.ADXL means yes.
grep -H ADXL /sys/bus/acpi/devices/*/path

# 2. Build and load the kernel module (needs kernel headers).
make load

# 3. Recover the address layout of NUMA node 0.
sudo ./adxl_check.py -N 0

# 4. Unload the module when finished.
make unload
```

## How to use it

| Task | Command |
|---|---|
| Recover the layout of node 2 | `sudo ./adxl_check.py -N 2` |
| Write it as a drama++ map | `sudo ./adxl_check.py -N 2 -w bios_map.txt` |
| Check a map from `measure` | `sudo ./adxl_check.py -N 2 -m map.txt` |
| Translate one address | `sudo ./adxl_check.py -d 0x9bacc05c80` |
| Save the BIOS answers | `sudo ./adxl_check.py -N 2 -s decode.csv.gz` |
| Reuse them later, without root | `./adxl_check.py -l decode.csv.gz -m map.txt` |

Use the node that the map was measured on. `./adxl_check.py -h` lists all options.

### Reading a map check

| Result | Meaning |
|---|---|
| `PASS` | Each map ID is exactly one physical bank. |
| `PASS (merged)` | Each map ID is a clean group of several banks. Timing may see them as one bank. |
| `FAIL` | The map splits a bank, or merges banks unevenly. |

The exit status is 0 for a pass, 1 for a fail and 2 for an error.

## How it works

```
adxl_check.py  ->  /proc/adxl_xlate  ->  adxl_decode()  ->  ADXL method
 (Python)          (adxl_xlate.ko)       (Linux kernel)     (BIOS, ACPI)
```

1. **Ask.** The script picks 20,000 random addresses on one NUMA node. The kernel module sends each one to the BIOS. The BIOS returns fields such as `ChannelId`, `BankGroup`, `Bank`, `Row` and `Column`. User programs cannot call `adxl_decode()`, so the script needs the module.
2. **Solve.** Each field bit is normally the XOR of a few address bits. The script solves for those bits as a system of linear equations over GF(2). It then verifies the answer on every sample.
3. **Find the offset.** Memory above 4 GiB is often shifted by the size of the I/O hole below it. The script tries offsets from 0 to 4 GiB in steps of 256 MiB. It keeps the offset that makes the most fields simple XORs.
4. **Compare.** For a map check, it counts how many BIOS banks share each map ID, and how many map IDs share each BIOS bank.

## Why it works

The memory controller sends every address to a fixed place in DRAM. The BIOS configures that layout at boot, so it can also translate an address back to its location. ADXL (Intel specification 338177) is a standard way to ask for this. Linux uses it to report which DIMM had a memory error.

The answers do not depend on timing noise, page policy or thresholds. That makes them a good independent check for `measure`. The tool only translates addresses. It never reads the memory at those addresses.

## What it cannot tell you

- **How banks behave.** The BIOS says where an address is, not whether two banks can work in parallel. On the Xeon Max 9462 it names 512 banks, but timing finds only 256 independent groups. Use `measure` or a bandwidth test for this.
- **Layouts that are not XORs.** For example, interleaving over 3 or 6 channels uses a division. The tool prints `not an XOR of address bits`, and does not write a map if this affects a bank field.
- **Memory below 4 GiB.** The tool skips it, because of the I/O hole.
- **Whether the BIOS is right.** A BIOS can have bugs. Compare with timing where you can.

## Using it on another machine

Copy this directory without `machines/`, or clone the repository. Then follow the quick start. Everything specific to one machine stays in `machines/<cpu>/`.

To record a machine for later:

```bash
make
sudo ./collect_info.sh
```

This saves:

- the CPU, NUMA, DIMM, BIOS, kernel and hugepage details
- the physical memory layout
- the BIOS translation of every node

The output goes to `machines/<cpu>/logs/<date-time>/`. The script loads the module if needed and unloads it afterwards. It does not save serial numbers, UUIDs or the host name. Read the files before you publish them.

## Troubleshooting

| Problem | Cause |
|---|---|
| `insmod`: No such device | The BIOS does not provide ADXL. |
| `insmod`: Key was rejected / Operation not permitted | Secure Boot blocks unsigned modules. |
| `insmod`: Invalid module format | The kernel changed. Run `make load` again to rebuild it. |
| `insmod`: File exists | The module is already loaded. |
| Build fails, headers not found | Install the headers, for example `linux-headers-$(uname -r)`. |

## Files

| File | Purpose |
|---|---|
| `adxl_xlate.c`, `Makefile` | kernel module that creates `/proc/adxl_xlate` |
| `adxl_check.py` | recovers the layout and checks maps |
| `pair_bw.cpp` | measures if bank pairs share bandwidth (`make pair_bw`). The options depend on the machine |
| `wpq_depth.cpp` | measures the depth of the write pending queue with timing and uncore counters (`make wpq_depth`) |
| `wpq_watermark.cpp` | measures when the write pending queue starts and stops draining (`make wpq_watermark`) |
| `wpq_watermark_summary.py` | turns the CSV file of `wpq_watermark` into estimates |
| `wpq_watermark_plot.py`, `wpq_depth_plot.py` | plot the CSV files of the two programs as PDFs (need matplotlib) |
| `plotstyle.py` | plot style shared by all plots |
| `wpq_common.h` | code shared by the two `wpq_*` programs |
| `collect_info.sh` | saves the information about a machine (list above) |
| `machines/` | maps and results, by machine and memory type |

Recorded machines: [Intel Xeon CPU Max 9462](machines/xeon-max-9462/README.md) ([results and reasoning](machines/xeon-max-9462/RESULTS.md))
