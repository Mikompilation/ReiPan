#!/usr/bin/env python3
"""Record a run of ReiPan, play it back, and check that nothing changed.

    replay.py record house --warp chapter=2 --script scripts/walk.txt --ticks 900
    replay.py play   house           one playback, logged
    replay.py check  house           two playbacks, compared with each other
                                     and with the recording's own log
    replay.py time   house           one playback at the normal rate, timed

Everything goes to --out (default: build/replays): house.rep is the recording,
house.<run>.tsv the state logs, house.<run>.times.tsv the timings and
house.<run>.txt what the game printed.  Without --script the recording is
whatever you play, until --ticks or until you close the window; the pointer is
off in menus meanwhile, and settings changed on the way are not recorded.

--warp takes REIPAN_WARP's words (src/reipan/debug/reipan_warp.cpp) and --event
REIPAN_EVENT's; both are kept in the recording.

The game runs with settings and saves of its own, kept in the output folder, so
a run neither reads nor touches yours.  Only where the game files are is taken
over, from your reipan.ini, from REIPAN_DATA_DIR or from --data (a folder or a
disc image).
"""

import argparse
import os
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))

# What a run has to agree on to be the same run.
SETTINGS = """[paths]
data_folder = {data}

[window]
mode = windowed
width = {width}
height = {height}

[render]
msaa = {msaa}

[smoothing]
picture_rate = {rate}

[title]
backdrop = classic
attract_movie = 0
"""


def data_folder():
    if os.environ.get("REIPAN_DATA_DIR"):
        return os.environ["REIPAN_DATA_DIR"]
    ini = os.path.join(os.environ.get("APPDATA", ""), "Mikompilation", "ReiPan",
                       "reipan.ini")
    try:
        with open(ini, encoding="utf-8") as settings:
            found = re.search(r"^data_folder\s*=\s*(.+?)\s*$", settings.read(), re.M)
            return found.group(1) if found else ""
    except OSError:
        return ""


def run(args, label, extra, fast):
    exe = os.path.abspath(args.exe)
    out = os.path.abspath(args.out)
    user = os.path.join(out, "user")
    log = os.path.join(out, f"{args.name}.{label}.tsv")
    times = os.path.join(out, f"{args.name}.{label}.times.tsv")
    data = args.data or data_folder()
    if not data:
        print("where are the game files? name them with --data")
        return None

    # A fresh folder each time: a save or a setting left by the last run would
    # make this one start from somewhere else.
    if os.path.isdir(user):
        shutil.rmtree(user)
    os.makedirs(user)
    width, height = args.size.split("x")
    with open(os.path.join(user, "reipan.ini"), "w", encoding="utf-8") as ini:
        ini.write(SETTINGS.format(data=data, width=width, height=height,
                                  rate=args.rate, msaa=args.msaa))
        for setting in args.set:
            key, value = setting.split("=", 1)
            section, key = key.split(".", 1)
            ini.write(f"\n[{section}]\n{key} = {value}\n")
    for old in (log, times):
        if os.path.exists(old):
            os.remove(old)

    env = {name: value for name, value in os.environ.items()
           if not name.upper().startswith("REIPAN_")}
    env["REIPAN_USER_DIR"] = user
    env["REIPAN_STATE_LOG"] = log
    env["REIPAN_TICK_TIMES"] = times
    if fast:
        env["REIPAN_REPLAY_FAST"] = "1"
    if args.motion:
        env["REIPAN_MOTION_LOG"] = os.path.join(out, f"{args.name}.{label}.motion.tsv")
    if args.pictures:
        env["REIPAN_PICTURE_CHECK"] = os.path.join(out, f"{args.name}.{label}.pictures.tsv")
    if args.save:
        env["REIPAN_PICTURE_SAVE"] = str(args.save)
    if args.script or "REIPAN_REPLAY" in extra:
        env["SDL_AUDIO_DRIVER"] = "dummy"   # nobody is listening
    env.update(extra)

    with open(os.path.join(out, f"{args.name}.{label}.txt"), "w",
              encoding="utf-8") as console:
        try:
            done = subprocess.run([exe], cwd=os.path.dirname(exe), env=env,
                                  stdout=console, stderr=subprocess.STDOUT,
                                  timeout=args.timeout)
        except subprocess.TimeoutExpired:
            print(f"{label}: still running after {args.timeout} s, stopped")
            return None
    if done.returncode != 0:
        print(f"{label}: the game ended with code {done.returncode}")
        return None
    if not os.path.exists(log):
        print(f"{label}: the game wrote no state log")
        return None
    return log


def compare(a, b):
    print(f"-- {os.path.basename(a)} / {os.path.basename(b)}", flush=True)
    return subprocess.run([sys.executable, os.path.join(HERE, "compare.py"), a, b]
                          ).returncode == 0


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("command", choices=("record", "play", "check", "time"))
    parser.add_argument("name")
    parser.add_argument("--exe", default=os.path.join(ROOT, "cmake-build-release",
                                                      "ReiPan", "ReiPan.exe"))
    parser.add_argument("--out", default=os.path.join(ROOT, "build", "replays"))
    parser.add_argument("--data", default="", help="folder or disc image of the game files")
    parser.add_argument("--warp", help="start here, as REIPAN_WARP: chapter=2,tp=0")
    parser.add_argument("--event", help="as REIPAN_EVENT: jump:164")
    parser.add_argument("--script", help="buttons to press; see scripts/")
    parser.add_argument("--ticks", type=int, help="ticks of normal play to record")
    parser.add_argument("--fast", action="store_true", help="do not wait for V-blanks")
    parser.add_argument("--rate", type=int, default=0,
                        help="pictures a second in play, between the ticks; 0: none")
    parser.add_argument("--msaa", type=int, default=1, help="1, 2, 4 or 8")
    parser.add_argument("--motion", action="store_true",
                        help="where she and the camera are in each: <name>.<run>.motion.tsv (motion.py)")
    parser.add_argument("--pictures", action="store_true",
                        help="compare those with their tick's: <name>.<run>.pictures.tsv")
    parser.add_argument("--save", type=int, metavar="TICK",
                        help="with --pictures: keep this one and the next: <name>.<run>.pictures.tsv.saved*.png")
    parser.add_argument("--set", action="append", default=[], metavar="SECTION.KEY=VALUE",
                        help="a line for reipan.ini, in the recording and in its playbacks:"
                             " over_shoulder_camera.enabled=1")
    parser.add_argument("--size", default="640x448", help="the window, for timings")
    parser.add_argument("--timeout", type=int, default=600)
    args = parser.parse_args()

    os.makedirs(args.out, exist_ok=True)
    recording = os.path.join(os.path.abspath(args.out), args.name + ".rep")

    if args.command == "record":
        extra = {"REIPAN_RECORD": recording}
        if args.warp:
            extra["REIPAN_WARP"] = args.warp
        if args.event:
            extra["REIPAN_EVENT"] = args.event
        if args.script:
            extra["REIPAN_RECORD_SCRIPT"] = os.path.abspath(args.script)
        if args.ticks:
            extra["REIPAN_RECORD_TICKS"] = str(args.ticks)
        return 0 if run(args, "record", extra, args.fast) else 1

    extra = {"REIPAN_REPLAY": recording}
    if args.command == "play":
        return 0 if run(args, "play", extra, args.fast) else 1
    if args.command == "time":
        log = run(args, "time", extra, False)
        return subprocess.run([sys.executable, os.path.join(HERE, "timing.py"),
                               log[:-len(".tsv")] + ".times.tsv"]).returncode if log else 1

    first = run(args, "check1", extra, args.fast)
    # Windows loads one program file at the same address until it restarts, which
    # would hide an address that got into the log. A copy lands elsewhere.
    name, ending = os.path.splitext(os.path.abspath(args.exe))
    args.exe = f"{name}.check{ending}"
    shutil.copy2(name + ending, args.exe)
    try:
        second = first and run(args, "check2", extra, args.fast)
    finally:
        os.remove(args.exe)
    if not second:
        return 1
    same = compare(first, second)
    original = os.path.join(args.out, args.name + ".record.tsv")
    if os.path.exists(original):
        same = compare(original, first) and same
    print("PASS" if same else "FAIL")
    return 0 if same else 1


if __name__ == "__main__":
    sys.exit(main())
