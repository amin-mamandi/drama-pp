# Read bandwidth per bank under a writer, and bandwidth inside and outside of drains.
import sys
sys.path.insert(0, "../common")
from plotstyle import COLORS, LINE, legend, panels, rows, save

banks = rows("banks.csv")
base = {r["bank"]: r["read_gbps"] for r in banks if r["writer"] == "none"}


def left_over(writer, gap, which):
    """Read bandwidth of the chosen banks in % of the value without writes."""
    x = [r for r in banks if r["writer"] == writer and r["gap_cycles"] == gap and r["bank"] in which]
    return 100 * sum(r["read_gbps"] for r in x) / sum(base[b] for b in which)


fig, (loss, drain, share) = panels(3)
gaps = sorted({r["gap_cycles"] for r in banks if r["writer"] == "bank 0"}, reverse=True)
cases = [("banks 8-31", range(8), "24 other banks"), ("bank 31", range(8), "one other bank"),
         ("bank 0", range(1, 8), "bank 0: banks 1-7"), ("bank 0", [0], "bank 0: bank 0 itself")]
for color, (writer, which, name) in zip(COLORS, cases):
    x = [0] + [next(r["write_gbps"] for r in banks if r["writer"] == writer and r["gap_cycles"] == g) for g in gaps]
    loss.plot(x, [100] + [left_over(writer, g, which) for g in gaps], color=color, label=name, **LINE)
loss.set(xlabel="Write rate (GB/s)", ylabel="Read bandwidth left (%)", ylim=(0, 104), xlim=(0, None))
legend(loss, "One thread writes to")

d = sorted(rows("drains.csv"), key=lambda r: r["write_gbps"])
for color, key, name in ((COLORS[0], "read_gbps_outside", "reads, outside"), (COLORS[1], "read_gbps_in_drain", "reads, in a drain"),
                         (COLORS[4], "write_gbps_outside", "writes, outside"), (COLORS[2], "write_gbps_in_drain", "writes, in a drain")):
    drain.plot([r["write_gbps"] for r in d], [r[key] for r in d], color=color, label=name, **LINE)
drain.set(xlabel="Write rate (GB/s), random banks", ylabel="Bandwidth (GB/s)", ylim=(0, None), xlim=(0, None))
legend(drain)

share.plot([r["write_gbps"] for r in d], [100 * r["share_of_writes_in_drains"] for r in d], color=COLORS[2], label="writes sent in drains", **LINE)
share.plot([r["write_gbps"] for r in d], [100 * r["time_in_drains"] for r in d], color=COLORS[0], label="time in drains", **LINE)
share.set(xlabel="Write rate (GB/s), random banks", ylabel="Share (%)", ylim=(0, 100), xlim=(0, None))
legend(share, ncol=1)
save(fig)
