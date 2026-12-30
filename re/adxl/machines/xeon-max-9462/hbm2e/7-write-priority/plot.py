#!/usr/bin/env python3
"""Age classes of waiting writes, and what starts a drain. Also prints the age limits."""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../.."))
from plotstyle import BLUE, DDR5, LINE, ORANGE, legend, rows, save, separate, shades

bursts = rows("bursts.csv")
count, age, start = separate(3)
ages = shades(ORANGE, 4)

#writes per age class in one burst, no other load.
x = [r for r in bursts if r["bank_readers"] == 0]
for color, k in zip(ages, range(1, 5)):
    count.plot([r["burst"] for r in x], [r[f"age_{k}"] for r in x], color=color, label=f"{k}" + {1: " (new)", 4: " (oldest)"}.get(k, ""), **LINE)
count.set(xlabel="Writes sent in one burst (cache lines)", ylabel="Writes sent from each class", ylim=(0, None), xlim=(0, 98))
legend(count, "Age class when the write leaves")

# age limits for three service times. Each uses the largest burst that fills
# classes 1 to 3 before a drain changes the service time.
print("ns per write | age limits (us) of classes 1, 2, 3 | start of command class 2 (us)")
points = []
# On DDR5 a drain starts at 23 entries.
clock, commands = (1.1, 1) if DDR5 else (0.8, 2)                      # counter GHz, commands per write
for readers, burst in ((0, 24), (1, 20), (2, 16)) if DDR5 else ((0, 64), (1, 52), (2, 40)):
    r = next(r for r in bursts if r["bank_readers"] == readers and r["burst"] == burst)
    step = r["occupancy"] / clock / (burst * (burst + 1) / 2)          # ns
    other = r["inserts"] - burst                                     # writes that are not ours
    limits, total = [], -other
    for k in (1, 2, 3):
        total += r[f"age_{k}"]
        limits.append(total * step / 1e3)
    raised = (r["wr_class1"] / commands - other) * step / 1e3
    points.append((step, limits))
    print(f"{step:12.1f} | {limits[0]:.2f} {limits[1]:.2f} {limits[2]:.2f} | {raised:.2f}")
for color, k in zip(ages[1:], range(3)):
    age.plot([p[0] for p in points], [p[1][k] for p in points], color=color, label=f"{k + 1} to {k + 2}", **LINE)
age.set(xlabel="Time to serve one write (ns)", ylabel="Age when the class changes (µs)", ylim=(0, 3.5), xlim=(80, 160) if DDR5 else (40, 110))
legend(age, "Class change")

# causes of drains against the write rate.
x = sorted((r for r in rows("rates.csv") if r["readers"] == 12), key=lambda r: r["inserts"])
for color, key, name in ((ORANGE, "starts_age", "a write is too old"), (BLUE, "starts_level", "the queue is too full")):
    start.plot([r["inserts"] * .064 for r in x], [r[key] for r in x], color=color, label=name, **LINE)
start.set(xlabel="Write rate, with 12 readers (GB/s)", ylabel="Drains started per µs", ylim=(0, None), xlim=(0, None))
legend(start, "Drain starts because")
save(count, "age-classes.pdf")
save(age, "age-limits.pdf")
save(start, "drain-causes.pdf")
