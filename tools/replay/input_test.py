#!/usr/bin/env python3
"""Build and run input_test.cpp with the flags of an existing release build.

    python input_test.py [--build cmake-build-release]

SDL comes from that build; the test ends up in build/.
"""

import argparse
import os
import re
import shlex
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
SOURCES = """tools/replay/input_test.cpp src/system/pad/pad.c src/sdk/libpad.cpp
src/reipan/io/reipan_input.cpp src/reipan/io/reipan_gyro.cpp
src/reipan/io/reipan_game_mouse.cpp src/reipan/gameplay/reipan_mouse_actions.cpp
src/reipan/os/reipan_step.cpp""".split()


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--build", default=os.path.join(ROOT, "cmake-build-release"))
    args = parser.parse_args()

    with open(os.path.join(args.build, "build.ninja"), encoding="utf-8") as ninja:
        text = ninja.read()
    rule = text[text.index("CMakeFiles/ReiPan.dir/src/sdk/libpad.cpp.obj:"):][:6000]
    flags = [part for name in ("DEFINES", "FLAGS", "INCLUDES")
             for part in shlex.split(re.search(rf"^  {name} = (.*)$", rule, re.M).group(1))]
    link = text[text.index("CXX_EXECUTABLE_LINKER__ReiPan"):]
    libraries = [part for part in shlex.split(re.search(r"^  LINK_LIBRARIES = (.*)$", link, re.M)
                                              .group(1).replace("\\", "/"))
                 if part.startswith("-l")]
    exe = os.path.join(ROOT, "build", "input_test.exe" if os.name == "nt" else "input_test")
    os.makedirs(os.path.dirname(exe), exist_ok=True)
    command = (["g++", *flags, "-o", exe, "-x", "c++"]
               + [os.path.join(ROOT, source) for source in SOURCES]
               + ["-x", "none", os.path.join(args.build, "_deps", "sdl3-build", "libSDL3.a")]
               + libraries)
    if subprocess.run(command, cwd=args.build).returncode != 0:
        return 1
    return subprocess.run([exe]).returncode


if __name__ == "__main__":
    sys.exit(main())
