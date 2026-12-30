#!/usr/bin/env python3
"""Read bandwidth per bank under a writer, and bandwidth inside and outside of drains."""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../.."))
from plotstyle import AMBER, BLUE, GREEN, LINE, ORANGE, RED, legend, line_style, rows, save, separate

banks = rows("banks.csv")
base = {r["bank"]: r["read_gbps"] for r in banks if r["writer"] == "none"}


def left_over(writer, gap, which):
    """Read bandwidth of the chosen banks in % of the value without writes."""
    x = [r for r in banks if r["writer"] == writer and r["gap_cycles"] == gap and r["bank"] in which]
    return 100 * sum(r["read_gbps"] for r in x) / sum(base[b] for b in which)


loss, drain, share = separate(3)
gaps = sorted({r["gap_cycles"] for r in banks if r["writer"] == "bank 0"}, reverse=True)
for color, writer, which, name in ((BLUE, "banks 8-31", range(8), "0-7 / 8-31"), (GREEN, "bank 31", range(8), "0-7 / 31"),
                                   (ORANGE, "bank 0", range(1, 8), "1-7 / 0"), (RED, "bank 0", [0], "0 / 0 (same)")):
    x = [0] + [next(r["write_gbps"] for r in banks if r["writer"] == writer and r["gap_cycles"] == g) for g in gaps]
    loss.plot(x, [100] + [left_over(writer, g, which) for g in gaps], color=color, label=name, **LINE)
loss.set(xlabel="Write rate of one thread (GB/s)", ylabel="Read bandwidth left (%)", ylim=(0, 104), xlim=(0, None))
legend(loss, "Banks read / banks written")

d = sorted(rows("drains.csv"), key=lambda r: r["write_gbps"])
x = [r["write_gbps"] for r in d]
for color, kind in ((BLUE, "read"), (ORANGE, "write")):
    drain.plot(x, [r[f"{kind}_gbps_outside"] for r in d], color=color, ls="--", **LINE)
    drain.plot(x, [r[f"{kind}_gbps_in_drain"] for r in d], color=color, **LINE)
drain.set(xlabel="Write rate, random banks (GB/s)", ylabel="Bandwidth in that period (GB/s)", ylim=(0, None), xlim=(0, None))
legend(drain, None, 2, [line_style("reads", color=BLUE, lw=3), line_style("writes", color=ORANGE, lw=3),
                                                     line_style("during a drain"), line_style("outside drains", ls="--")])

share.plot(x, [100 * r["share_of_writes_in_drains"] for r in d], color=ORANGE, label="all writes", **LINE)
share.plot(x, [100 * r["time_in_drains"] for r in d], color=AMBER, label="all time", **LINE)
share.set(xlabel="Write rate, random banks (GB/s)", ylabel="Share spent in drains (%)", ylim=(0, 100), xlim=(0, None))
legend(share, "Share of")
save(loss, "read-bandwidth-left.pdf")
save(drain, "bandwidth-in-drains.pdf")
save(share, "share-in-drains.pdf")
