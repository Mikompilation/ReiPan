#!/usr/bin/env python3
"""Check that the pictures between two ticks lie on the way from one to the next.

    replay.py play house --fast --rate 120 --motion
    motion.py build/replays/house.play.motion.tsv [--worst 12]

For the player's place and facing, some of her joints, the camera and the
flashlight: how far each picture is from where an even movement between its two
ticks would have it.  That is a yardstick only, nothing in the game is mixed
that way: a joint's curve or an ease may leave the line a little, but a picture
that is off by much of the step, or by more than the step is long, is a jerk.
"One tick's input" is a real cause of those: a picture goes by what is known
then, and the next tick may have decided on something else (a motion begins, a
wall, a cut of the camera).
"""

import argparse
import math
import os
from collections import defaultdict

GROUPS = [("place", "x y z", 0.02), ("facing", "yaw", 0.002), ("view pitch", "pitch", 0.002),
          ("camera", "ex ey ez", 0.02), ("camera direction", "dx dy dz", 0.002),
          ("fov", "fov", 0.001), ("light", "lx ly lz", 0.02),
          ("light direction", "ldx ldy ldz", 0.002), ("head", "j15x j15y j15z", 0.02),
          ("hips", "j1x j1y j1z", 0.02), ("joint 7", "j7x j7y j7z", 0.03),
          ("joint 11", "j11x j11y j11z", 0.03), ("joint 24", "j24x j24y j24z", 0.03)]


def read(path):
    with open(path, encoding="utf-8") as f:
        names = f.readline().split()
        for line in f:
            yield dict(zip(names, line.split()))


def parts(path, off, worst):
    """<log>.parts: everything but the player, by kind of thing."""
    series = defaultdict(dict)
    with open(path, encoding="utf-8") as f:
        for line in f:
            tick, share, name, *at = line.split()
            series[name].setdefault(int(tick), []).append((float(share), [float(v) for v in at]))
    kinds = defaultdict(lambda: [0, 0, 0, [], []])
    for name, ticks in series.items():
        owner, what = name.split(".")[:2]
        kind = kinds[owner.rstrip("0123456789") + " " + what.rstrip("0123456789")]
        least = 0.002 if what.startswith("spring") else 0.02
        for tick, rows in ticks.items():
            after = ticks.get(tick + 1)
            if after is None or len(rows) < 2 or rows[0][0] != 0.0:
                continue
            a = rows[0][1]
            d = [v - w for v, w in zip(after[0][1], a)]
            step = math.dist(after[0][1], a)
            for share, at in rows[1:]:
                gone = math.dist(at, a)
                if step < least and gone < least:
                    continue
                kind[0] += 1
                miss = math.sqrt(sum((v - w - e * share) ** 2 for v, w, e in zip(at, a, d)))
                if gone < least * 0.05:
                    kind[1] += 1
                elif miss <= off * step + least:
                    kind[2] += 1
                    kind[4].append(miss / max(step, least))
                else:
                    kind[3].append((miss, step, gone, tick, share, name))
    for title, (moving, repeats, good, jerks, offs) in sorted(kinds.items()):
        offs.sort()
        print(f"{title:17s} {moving:7d} {repeats:7d} {good:10d} {len(jerks):6d}   {offs[len(offs) // 2] if offs else 0:.3f}")
        jerks.sort(key=lambda j: -j[0])
        for miss, step, gone, tick, share, name in jerks[:worst]:
            print(f"    tick {tick} share {share:.2f}: off {miss:.3f}, step {step:.3f}, gone {gone:.3f}; {name}")


def wrap(a):
    return (a + math.pi) % (2 * math.pi) - math.pi


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("log")
    parser.add_argument("--worst", type=int, default=0, help="list that many for each")
    parser.add_argument("--off", type=float, default=0.25, help="of the step, to count as a jerk")
    args = parser.parse_args()

    ticks = defaultdict(list)
    for row in read(args.log):
        ticks[int(row["tick"])].append(row)
    print(f"{'':17s} {'moving':>7s} {'repeat':>7s} {'on the way':>10s} {'jerks':>6s}   median off, of the step")
    for name, columns, least in GROUPS:
        columns = columns.split()
        moving = repeats = good = 0
        jerks, offs = [], []
        for tick, rows in ticks.items():
            if tick + 1 not in ticks or len(rows) < 2:
                continue
            after = ticks[tick + 1][0]
            a = [float(rows[0][c]) for c in columns]
            d = [float(after[c]) - v for c, v in zip(columns, a)]
            if name == "facing":
                d = [wrap(d[0])]
            step = math.sqrt(sum(v * v for v in d))
            for row in rows[1:]:
                p = float(row["share"])
                at = [float(row[c]) - v for c, v in zip(columns, a)]
                if name == "facing":
                    at = [wrap(at[0])]
                gone = math.sqrt(sum(v * v for v in at))
                off = math.sqrt(sum((v - w * p) ** 2 for v, w in zip(at, d)))
                if step < least and gone < least:
                    continue
                moving += 1
                if gone < least * 0.05:
                    repeats += 1
                elif off <= args.off * step + least:
                    good += 1
                    offs.append(off / max(step, least))
                else:
                    jerks.append((off, step, tick, p, rows[0], after))
        offs.sort()
        middle = offs[len(offs) // 2] if offs else 0.0
        print(f"{name:17s} {moving:7d} {repeats:7d} {good:10d} {len(jerks):6d}   {middle:.3f}")
        jerks.sort(key=lambda j: -j[0])
        for off, step, tick, p, row, after in jerks[:args.worst]:
            print(f"    tick {tick} share {p:.2f}: off {off:.3f}, step {step:.3f}; mode {row['mode']}>{after['mode']}"
                  f" anime {row['anime']}>{after['anime']} motion {row['motion']}>{after['motion']}"
                  f" frame {row['frame']}>{after['frame']} blend {row['blend']}>{after['blend']} area {row['area']}>{after['area']}")
    if os.path.exists(args.log + ".parts"):
        parts(args.log + ".parts", args.off, args.worst)


if __name__ == "__main__":
    main()
