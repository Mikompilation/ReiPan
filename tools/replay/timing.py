#!/usr/bin/env python3
"""How long logic and drawing take: a summary of REIPAN_TICK_TIMES files.

    timing.py a.times.tsv [b.times.tsv ...]     one line an area, play only

Milliseconds on the game thread, median and 95th percentile.  `picture` is
draw + present: what showing one more picture of the same tick would cost.
With pictures between the ticks: `between` is what those of one tick took,
`rewind` its copying of the game's memory (part of the others), `period` from one
tick to the next, `late` how long after its time a picture went out and `shown`
how many pictures there were to a tick.
"""

import argparse
import statistics
import sys

PLAY = "32"     # phase Story_Normal
SETTLE = 60     # ticks left out after a room change, when its files come in


BETWEEN = ("between", "rewind", "period", "late", "shown")
MEANS = ("period", "shown")


def rows(path):
    with open(path, encoding="utf-8") as log:
        names = log.readline().split()
        for line in log:
            cells = line.split()
            if line.endswith("\n") and len(cells) == len(names):
                yield dict(zip(names, cells))


def spread(values):
    values = sorted(values)
    return f"{statistics.median(values):6.2f} {values[int(len(values) * 0.95)]:6.2f}"


def column(name, values):
    """A period is an average: ticks fall on pictures, so single ones vary."""
    return f"{statistics.mean(values):6.2f}  (avg)" if name in MEANS else spread(values)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("files", nargs="+")
    parser.add_argument("--least", type=int, default=100,
                        help="leave out areas with fewer ticks")
    args = parser.parse_args()

    columns = ("logic", "draw", "present", "other", "picture", "tick")
    found = False
    for path in args.files:
        areas = {}
        area, since = None, 0
        for row in rows(path):
            if row["phase"] != PLAY or row["area"] != area:
                area, since = (row["area"], 0) if row["phase"] == PLAY else (None, 0)
            since += 1
            if area is None or since <= SETTLE:
                continue
            ms = {name: float(row.get(name, 0)) for name in
                  ("logic", "draw", "present", "other") + BETWEEN}
            ms["picture"] = ms["draw"] + ms["present"]
            ms["tick"] = ms["logic"] + ms["picture"] + ms["other"]
            areas.setdefault(area, []).append(ms)

        shown = columns
        if any(tick["between"] for ticks in areas.values() for tick in ticks):
            shown += BETWEEN
        print(path)
        print("  area  ticks" + "".join(f"  {name:>13}" for name in shown))
        for area, ticks in sorted(areas.items(), key=lambda item: -len(item[1])):
            if len(ticks) < args.least:
                continue
            found = True
            print(f"  {area:>4}  {len(ticks):>5}" +
                  "".join("  " + column(name, [tick[name] for tick in ticks]) for name in shown))
    if not found:
        print("no area with enough ticks of play")
    return 0 if found else 1


if __name__ == "__main__":
    sys.exit(main())
