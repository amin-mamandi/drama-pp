"""Shared plot style and CSV reading for the controller tests (needs matplotlib)."""
import csv
import os

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.ticker import FuncFormatter, LogLocator

DDR5 = "ddr5" in os.getcwd().split(os.sep)      # run.sh plots in the results directory
COLORS = ["#17648a", "#c35c30", "#c1121f", "#000000", "#6a994e", "#a7c957", "#e09f3e", "#6c4675"]
LINE = dict(marker="o", ms=2.2, lw=1.1)
plt.rcParams.update({"font.family": "serif", "font.size": 8, "axes.labelsize": 8,
                     "xtick.labelsize": 7, "ytick.labelsize": 7, "pdf.fonttype": 42})


def rows(path):
    """CSV rows as dicts, with numbers converted."""
    def value(x):
        try:
            return float(x)
        except ValueError:
            return x
    with open(path) as f:
        return [{k: value(v) for k, v in r.items()} for r in csv.DictReader(f)]


def panels(n, width=None, height=2.8):
    fig, axes = plt.subplots(1, n, figsize=(width or min(7.4, 3.4 * n), height))
    axes = [axes] if n == 1 else list(axes)
    for ax in axes:
        ax.grid(True, lw=.3, alpha=.4)
    return fig, axes


def log_axis(axis, subs=(2, 5)):
    axis.axes.set_xscale("log") if axis.axis_name == "x" else axis.axes.set_yscale("log")
    axis.set_major_locator(LogLocator(base=10))
    axis.set_minor_locator(LogLocator(base=10, subs=subs))
    plain = FuncFormatter(lambda v, _: f"{v:g}")
    axis.set_major_formatter(plain)
    axis.set_minor_formatter(plain)


def legend(ax, title=None, ncol=2):
    """Legend above the axes, so that it never covers data."""
    ax.legend(title=title, title_fontsize=7, fontsize=6.5, ncol=ncol, frameon=True, framealpha=.9,
              loc="lower center", bbox_to_anchor=(.5, 1.02))


def save(fig, name="plot.pdf"):
    fig.tight_layout()
    fig.savefig(name, bbox_inches="tight", pad_inches=.03)
    if os.environ.get("PREVIEW"):
        fig.savefig(os.environ["PREVIEW"], dpi=130, bbox_inches="tight")
