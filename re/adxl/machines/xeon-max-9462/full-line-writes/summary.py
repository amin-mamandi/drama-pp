#!/usr/bin/env python3
"""Summarize the counters of all tests: partial writes and RFOs per 1000 full-line writes,
and underfill reads per second."""
import csv
import glob
import os

here = os.path.dirname(os.path.abspath(__file__))


def seconds(path, units):
    """Counting time (the event name has a comma, so count fields from the end): perf adds up the time of all units, before the correction for multiplexing."""
    with open(path) as f:
        r = next(l.split(",") for l in f if l[0].isdigit())
    return float(r[-4]) / (float(r[-3]) / 100) / units / 1e9


def values(path):
    with open(path) as f:
        return [float(l.split(",")[0]) for l in f if l[0].isdigit()]


with open(os.path.join(here, "counters.csv"), "w") as f:
    out = csv.writer(f)
    out.writerow("memory,test,program,full_writes_M,partial_writes_M,partial_per_1000_writes,underfill_reads_M_lines_per_s,rfo_per_1000_writes".split(","))
    for mem, commands, units in (("hbm2e", 2, 32), ("ddr5", 1, 8)):
        for cha in sorted(glob.glob(f"{here}/{mem}/*/counters-*-cha.csv")):
            full, partial = values(cha)
            rfo, = values(cha.replace("-cha.csv", "-cores.csv"))
            dram = cha.replace("-cha.csv", "-dram.csv")
            _, underfill, _ = values(dram)
            name = os.path.basename(cha)[9:-8]
            row = [mem, os.path.basename(os.path.dirname(cha)), name, f"{full / 1e6:.1f}", f"{partial / 1e6:.3f}",
                   f"{1000 * partial / (full + partial):.3f}", f"{underfill / commands / 1e6 / seconds(dram, units):.2f}", f"{1000 * rfo / full:.3f}"]
            out.writerow(row)
            print(" ".join(f"{x:>18}" for x in row))
