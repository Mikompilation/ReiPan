#!/usr/bin/env python3
"""Sum up a picture check (replay.py play NAME --rate 60 --pictures).

    pictures.py build/replays/house.play.pictures.tsv

A row is a picture between two ticks, compared with the one its tick showed:
how many of its pixels differ, and by how much at most (of 255).  With more than
one file, of the same recording at different rates, the ticks' own pictures are
compared too.
"""

import sys


def main():
    first = None
    for path in sys.argv[1:]:
        with open(path, encoding="utf-8") as log:
            next(log)
            rows = [line.split("\t") for line in log if line.endswith("\n")]
        off = [(int(tick), int(area), int(pixels), int(most))
               for tick, area, _, pixels, most, _ in rows if int(pixels)]
        between = sum(float(row[2]) > 0 for row in rows)
        print(f"{path}: {between} pictures between ticks, {between - len(off)} the same as their tick's")
        runs = []
        for row in off:
            if runs and row[0] - runs[-1][-1][0] <= 2:
                runs[-1].append(row)
            else:
                runs.append([row])
        for run in runs[:20]:
            print(f"    ticks {run[0][0]}-{run[-1][0]}, area {run[0][1]}: "
                  f"up to {max(r[2] for r in run)} pixels, off by up to {max(r[3] for r in run)}")
        if len(runs) > 20:
            print(f"    and {len(runs) - 20} more")
        ticks = {int(row[0]): row[5].strip() for row in rows}
        if first is None:
            first = ticks
        else:
            both = [tick for tick in ticks if tick in first]
            other = [tick for tick in both if ticks[tick] != first[tick]]
            print(f"    {len(both)} ticks also in {sys.argv[1]}, "
                  f"{len(other)} with another picture {other[:10] if other else ''}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
