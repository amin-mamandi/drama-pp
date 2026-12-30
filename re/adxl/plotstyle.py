"""Plot style and CSV reading shared by all plots in this directory (needs matplotlib).

A plot script reads DIR/logs/*.csv and writes DIR/*.pdf. DIR is the first argument
of the script, or the directory of the script. Every plot is its own file, except plots that
must be compared side by side. All plots fit one column of a two-column paper (ISCA) at
their real size, so do not scale them in LaTeX.
"""
import csv
import os
import sys

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
from matplotlib.colors import to_rgb
from matplotlib.lines import Line2D
from matplotlib.ticker import FuncFormatter, LogLocator

DIR = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else os.path.dirname(sys.argv[0]))
DDR5 = "ddr5" in DIR.split(os.sep)
MEMORY = "DDR5" if DDR5 else "HBM2e"

COLORS = BLUE, ORANGE, RED, BLACK, GREEN, LIME, AMBER, PURPLE = [
    "#17648a", "#c35c30", "#c1121f", "#000000", "#6a994e", "#a7c957", "#e09f3e", "#6c4675"]
WPQ, TOR, INGRESS = BLUE, ORANGE, GREEN         # one color per queue, in all plots and diagrams
LINE = dict(marker="o", ms=2.2, lw=1.1)
BAR = dict(edgecolor="black", linewidth=.4, zorder=2)
WIDTH, HEIGHT = 3.33, 1.5                       # inches: one column of the ISCA template
NOTE = 6                                        # font size of notes inside the axes

plt.rcParams.update({
    "font.family": "serif", "font.serif": ["Times New Roman", "Liberation Serif", "DejaVu Serif"],
    "font.size": 7.5, "axes.labelsize": 7.5, "xtick.labelsize": 6.5, "ytick.labelsize": 6.5, "pdf.fonttype": 42,
    "axes.linewidth": .6, "axes.axisbelow": True, "axes.labelpad": 1.5,
    "xtick.major.width": .5, "ytick.major.width": .5, "xtick.minor.width": .4, "ytick.minor.width": .4,
    "xtick.major.size": 2.5, "ytick.major.size": 2.5, "xtick.minor.size": 1.5, "ytick.minor.size": 1.5,
    "xtick.major.pad": 2, "ytick.major.pad": 2,
    "legend.fancybox": False, "legend.edgecolor": "#808080", "patch.linewidth": .5})


def rows(name):
    """Rows of DIR/logs/NAME as dicts, with numbers converted."""
    def value(x):
        try:
            return float(x)
        except ValueError:
            return x
    with open(os.path.join(DIR, "logs", name)) as f:
        return [{k: value(v) for k, v in r.items()} for r in csv.DictReader(f)]


def shades(color, n):
    """n shades of one color, light to dark, for an ordered quantity."""
    rgb = to_rgb(color)
    mix = [1.0] if n == 1 else [.5 + .5 * i / (n - 1) for i in range(n)]
    return [tuple(1 - m * (1 - c) for c in rgb) for m in mix]


def panels(n, width=WIDTH, height=HEIGHT, sharey=False):
    fig, axes = plt.subplots(1, n, figsize=(width, height), sharey=sharey)
    axes = [axes] if n == 1 else list(axes)
    for ax in axes:
        ax.grid(True, lw=.3, alpha=.4)
    return fig, axes


def separate(n=1, width=WIDTH, height=HEIGHT):
    """n axes, each in its own figure."""
    return [panels(1, width, height)[1][0] for _ in range(n)]


def log_axis(axis, subs=(2, 3, 5)):
    """Log scale with plain numbers: 1, 2, 3, 5, 10."""
    getattr(axis.axes, f"set_{axis.axis_name}scale")("log")
    axis.set_major_locator(LogLocator(base=10))
    axis.set_minor_locator(LogLocator(base=10, subs=subs))
    plain = FuncFormatter(lambda v, _: f"{v:g}")
    axis.set_major_formatter(plain)
    axis.set_minor_formatter(plain)
    axis.set_tick_params(which="minor", labelsize=5.8)


def mark(ax, text, x=None, y=None, at=.5, ha=None, va=None, color="#555555"):
    """Dashed reference line with a note. 'at' is the place along the line, from 0 to 1."""
    if x is not None:
        ax.axvline(x, color=color, ls="--", lw=.8, zorder=1.5)
        ax.annotate(text, (x, at), xycoords=ax.get_xaxis_transform(), xytext=(-2 if ha != "left" else 2, 0),
                    textcoords="offset points", ha=ha or "right", va=va or "center", fontsize=NOTE, color=color)
    else:
        ax.axhline(y, color=color, ls="--", lw=.8, zorder=1.5)
        ax.annotate(text, (at, y), xycoords=ax.get_yaxis_transform(), xytext=(0, 1.5 if va != "top" else -1.5),
                    textcoords="offset points", ha=ha or "center", va=va or "bottom", fontsize=NOTE, color=color)


def line_style(label, **kw):
    """Legend entry for a line style."""
    return Line2D([], [], **{"color": "#555555", "lw": 1.1, **kw}, label=label)


def legend(ax, title=None, ncol=2, handles=None, outside=False):
    """Ask for a boxed legend. save() finds the place: inside the axes where nothing is drawn, else above."""
    ax.wanted = dict(title=title, ncol=ncol, outside=outside,
                     handles=handles or ax.get_legend_handles_labels()[0])


def draw_legend(ax, ncol, loc, at):
    w = ax.wanted
    box = ax.legend(handles=w["handles"], title=w["title"], ncol=ncol, loc=loc, bbox_to_anchor=at, frameon=True,
                    framealpha=1, title_fontsize=6.2, fontsize=6, borderaxespad=0, borderpad=.25,
                    labelspacing=.15, columnspacing=.7, handlelength=1.3, handletextpad=.35)
    box.get_frame().set_linewidth(.4)
    return box


def ink(ax):
    """Pixels of the axes that are not empty (without the grid), and their box."""
    fig = ax.figure
    grid = [g for g in ax.get_xgridlines() + ax.get_ygridlines() if g.get_visible()]
    for g in grid:
        g.set_visible(False)
    fig.canvas.draw()
    pixels = np.asarray(fig.canvas.buffer_rgba())[::-1, :, :3]
    for g in grid:
        g.set_visible(True)
    box = ax.get_window_extent()
    x0, y0, x1, y1 = (int(round(v)) for v in (box.x0 + 3, box.y0 + 3, box.x1 - 3, box.y1 - 3))
    return (pixels[y0:y1, x0:x1] < 250).any(axis=2), (x0, y0)


def place_legend(ax):
    """Largest free place for the legend, over the wanted number of columns and other ones."""
    fig, w = ax.figure, ax.wanted
    if not w["outside"]:
        used, (x0, y0) = ink(ax)
        rows, cols = used.shape
        total = np.pad(used.cumsum(0).cumsum(1), ((1, 0), (1, 0)))
        best = None
        for ncol in dict.fromkeys((w["ncol"], 2, 1, 3, 4)):
            size = draw_legend(ax, ncol, "lower left", (0, 0)).get_window_extent(fig.canvas.get_renderer())
            wide, high = int(size.width) + 2, int(size.height) + 2
            for gap in (14, 10, 7, 5):                 # free pixels around the legend (at 200 dpi)
                W, H = wide + 2 * gap - 6, high + 2 * gap - 6
                if W > cols or H > rows:
                    continue
                free = total[H:, W:] - total[:-H, W:] - total[H:, :-W] + total[:-H, :-W] == 0
                ys, xs = np.nonzero(free)
                if len(ys):
                    # nearest to a corner, upper corners first
                    far = np.minimum(xs, cols - W - xs) + np.minimum(rows - H - ys, ys + 20)
                    k = far.argmin()
                    score = (gap >= 10, ncol == w["ncol"], gap, -far[k])
                    if best is None or score > best[0]:
                        best = score, ncol, xs[k] + gap - 3, ys[k] + gap - 3
        ax.get_legend().remove()
        if best:
            at = ax.transAxes.inverted().transform((x0 + best[2], y0 + best[3]))
            draw_legend(ax, best[1], "lower left", at)
            return False
    room = ax.get_window_extent().x1 - 4
    n = len(w["handles"])
    for lines in range(1, n + 1):                      # as few lines as possible, evenly filled
        box = draw_legend(ax, -(-n // lines), "lower right", (1, 1.03))
        if box.get_window_extent(fig.canvas.get_renderer()).width < room:
            break
    return True


def wrap(axis_label, room, length):
    """Break an axis label that is longer than its axis."""
    words = axis_label.get_text()
    if length > room and "\n" not in words:
        middle = min((i for i, c in enumerate(words) if c == " "), key=lambda i: abs(i - len(words) / 2))
        axis_label.set_text(words[:middle] + "\n" + words[middle + 1:])
        axis_label.set_linespacing(.95)


def save(fig, name):
    """Write a figure, or the figure of an axis, to DIR/NAME."""
    fig = fig if hasattr(fig, "savefig") else fig.figure
    fig.set_dpi(200)
    layout = dict(pad=.15, w_pad=.6)
    fig.tight_layout(**layout)
    fig.canvas.draw()
    for ax in fig.axes:
        box = ax.get_window_extent()
        center = (box.y0 + box.y1) / 2                 # labels are centered on the axis
        wrap(ax.yaxis.label, 1.9 * min(center, fig.bbox.height - center), ax.yaxis.label.get_window_extent().height)
        wrap(ax.xaxis.label, 1.12 * box.width, ax.xaxis.label.get_window_extent().width)
    fig.tight_layout(**layout)
    wanted = [ax for ax in fig.axes if hasattr(ax, "wanted")]
    above = [ax.get_legend() for ax in wanted if place_legend(ax)]
    if above:                                       # make room at the top only
        high = max(box.get_window_extent(fig.canvas.get_renderer()).height for box in above) / fig.bbox.height
        fig.subplots_adjust(top=fig.subplotpars.top - high - .02)
    fig.savefig(os.path.join(DIR, name), bbox_inches="tight", pad_inches=.01, metadata={"CreationDate": None})
    plt.close(fig)
