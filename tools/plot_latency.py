#!/usr/bin/env python3
"""Draws the latency histograms written by `replay --csv` as a PNG image, one above the other on the same scale.

Usage: tools/plot_latency.py latency.png "Baseline book=baseline.csv" "Fast book=fast.csv"
The last book is the highlighted one.
"""

import argparse
import csv
import math

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.ticker import MultipleLocator

SURFACE, INK, QUIET, GRID = "#ffffff", "#191919", "#666666", "#e6e6e6"
HIGHLIGHT, MUTED = "#257de0", "#a3a3a3"
BINS_PER_DECADE = 40
PERCENTILES = (50.0, 99.0, 99.9)


def read_samples(path):
    """Returns the (nanoseconds, count) pairs of every message class, sorted by latency."""
    with open(path, newline="", encoding="utf-8") as file:
        return sorted((float(row["nanoseconds"]), int(row["count"])) for row in csv.DictReader(file))


def percentile(samples, percentage):
    """Smallest latency that at least `percentage` % of the messages did not exceed."""
    target = sum(count for _, count in samples) * percentage / 100
    seen = 0
    for nanoseconds, count in samples:
        seen += count
        if seen >= target:
            return nanoseconds
    return samples[-1][0]


def format_time(nanoseconds):
    """Readable duration: 250 ns, 1.5 µs."""
    return f"{nanoseconds:.0f} ns" if nanoseconds < 1000 else f"{nanoseconds / 1000:.3g} µs"


def log_bins(samples):
    """Share of the messages (%) in bins of equal width on a logarithmic scale: {bin index: share}."""
    total = sum(count for _, count in samples)
    shares = {}
    for nanoseconds, count in samples:
        index = math.floor(math.log10(max(nanoseconds, 1)) * BINS_PER_DECADE)
        shares[index] = shares.get(index, 0) + 100 * count / total
    return shares


def draw_book(axes, name, samples, top, color):
    """Draws one histogram with its percentiles."""
    shares = log_bins(samples)
    lefts = [10 ** (index / BINS_PER_DECADE) for index in shares]
    widths = [10 ** ((index + 1) / BINS_PER_DECADE) - left for index, left in zip(shares, lefts)]
    axes.bar(lefts, shares.values(), widths, align="edge", color=color, edgecolor=SURFACE, linewidth=0.8, zorder=2)

    # Labels go down like stairs, so that close percentiles stay readable.
    axes.set_ylim(0, top * 1.3)
    for step, percentage in enumerate(PERCENTILES):
        value = percentile(samples, percentage)
        height = top * (1.2 - 0.2 * step)
        axes.plot([value, value], [0, height], color=INK, linewidth=1, linestyle=(0, (4, 3)), zorder=3)
        axes.annotate(f"p{percentage:g}  {format_time(value)}", (value, height), xytext=(6, 0),
                      textcoords="offset points", va="center", fontsize=10.5, color=INK, zorder=4,
                      bbox={"facecolor": SURFACE, "edgecolor": "none", "pad": 1.5})

    axes.set_facecolor(SURFACE)
    axes.set_title(name, loc="left", fontsize=11.5, fontweight="bold", color=INK)
    axes.yaxis.set_major_locator(MultipleLocator(5))
    axes.yaxis.set_major_formatter(lambda value, _: f"{value:g} %")
    axes.tick_params(colors=QUIET, labelsize=9.5, length=0)
    axes.grid(axis="y", color=GRID, linewidth=0.8, zorder=0)
    for side in ("top", "right", "left"):
        axes.spines[side].set_visible(False)
    axes.spines["bottom"].set_color(GRID)


def draw(books, output):
    """Draws every book on the same scales and saves the image."""
    plt.rcParams["font.family"] = "sans-serif"
    figure, grid = plt.subplots(len(books), 1, figsize=(9, 1.6 + 2.6 * len(books)), dpi=200, facecolor=SURFACE,
                                sharex=True, squeeze=False)
    top = max(max(log_bins(samples).values()) for _, samples in books)
    for index, (name, samples) in enumerate(books):
        draw_book(grid[index][0], name, samples, top, HIGHLIGHT if index == len(books) - 1 else MUTED)

    last = grid[-1][0]
    last.set_xscale("log")
    last.set_xlim(min(percentile(samples, 0.01) for _, samples in books) * 0.8,
                  max(percentile(samples, 99.9) for _, samples in books) * 2.2)
    low, high = last.get_xlim()
    ticks = [t for t in (10, 20, 50, 100, 200, 500, 1000, 2000, 5000, 10_000) if low <= t <= high]
    last.set_xticks(ticks, [format_time(t) for t in ticks])
    last.minorticks_off()
    last.set_xlabel("Latency of one message (logarithmic scale). The longest ones are outside the chart.",
                    color=QUIET, fontsize=10)

    name, samples = books[-1]
    title = f"{name}: 99 % of the messages take less than {format_time(percentile(samples, 99))}"
    figure.suptitle(title, x=0.012, ha="left", fontsize=14, fontweight="bold", color=INK)
    figure.supylabel("Share of messages", color=QUIET, fontsize=10)
    figure.tight_layout()
    figure.savefig(output, facecolor=SURFACE)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("png", help="image to create")
    parser.add_argument("books", nargs="+", metavar="NAME=CSV", help="book name and file written by replay --csv")
    arguments = parser.parse_args()
    books = []
    for book in arguments.books:
        name, separator, path = book.partition("=")
        if not separator:
            parser.error(f"expected NAME=CSV, got {book}")
        books.append((name, read_samples(path)))
    draw(books, arguments.png)


if __name__ == "__main__":
    main()
