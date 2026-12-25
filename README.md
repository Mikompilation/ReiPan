# ReiPan
Fatal Frame 3 PC Port

![logo](resources/reipan.png)

[![Discord](https://badgen.net/badge/icon/discord?icon=discord&label)](https://discord.gg/Ap4Sfcmwd9)
![Downloads](https://img.shields.io/github/downloads/Mikompilation/ReiPan/total)

## Build

Requires a C/C++ compiler, CMake, Make, Git and SDL3's system development
packages. Dependencies are fetched automatically. Linux builds a minimal static
FFmpeg (MPEG-2 decoder, parser and colour conversion); movie demuxing and PCM
audio are handled by the game. Windows uses prebuilt FFmpeg from `extern/ffmpeg`.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

The executable is `build/ReiPan/ReiPan`. To reuse checked-in shader bytecode,
configure with `-DREIPAN_COMPILE_SHADERS=OFF`.

## Releases

Builds are published as numbered releases (`vMAJOR.MINOR.PATCH`), which replace
the old nightly build; the last nightly is still up as the `nightly` pre-release.
Releases are made by hand only: pushing to `main` releases nothing. Run the
workflow (**Actions → Release → Run workflow**) on `main`, and
`.github/workflows/Release.yml` takes the highest `vX.Y.Z` tag, raises one part
of it, builds both platforms and publishes the zips under the new tag. Choose:

- which part to raise (**bump**): patch by default, or minor or major;
- or exactly the version to release (**version**, e.g. `1.0.0`), whatever the
  count says. A version with a label (`1.0.0-rc.1`) is published as a
  pre-release, and the count carries on from the last plain `vX.Y.Z`.

A run always releases, even when nothing that ships (`src/`, `resources/`,
`extern/`, `cmake/`, `CMakeLists.txt`) changed since the last release, and a
failed build leaves its number unused. Releases run one at a time: a run started
while another is building waits for it, and GitHub keeps only one waiting, so a
third run cancels the one that was waiting.

Each release lists the **Additions** and **Fixes** since the one before, one
line per commit. A commit is sorted by its subject: one that starts with *Fix*,
*Correct*, *Restore*, *Prevent*... or says something was broken, crashed or no
longer happens is a fix, and anything else an addition. Merges and commits that
touch only docs or CI are left out. To choose for yourself, put a line in the
commit message:

```
Release-note: fix        (or: addition, skip)
```

The version is in the log banner (`dev` for any other build).

| zip | built with |
|---|---|
| `ReiPan_windows_vX.Y.Z.zip` | MinGW (MSYS2) on `windows-latest`, prebuilt FFmpeg from `extern/ffmpeg` |
| `ReiPan_linux_vX.Y.Z.zip` | gcc-14 in Valve's Steam Runtime 3 SDK (Steam Deck; glibc 2.31 or newer), minimal FFmpeg from source |

## Game files

ReiPan does not include the game, and only the European version works: Project
Zero 3, SLES-53825. The first time it starts without finding it, it asks for your
own copy:

- **Disc image (.iso):** ReiPan plays straight from it.
- **IMG_BD.BIN:** the game's data copied from the disc, with `ZERO3.FHD` from the
  disc in the same folder.

Your choice is checked, then saved as `data_folder` under `[paths]` in
`reipan.ini`. Change it later in **Settings → Game data folder…**. A folder holding those
files beside the executable or above it is found without asking.

## Graphics API

ReiPan picks a graphics API by itself: Direct3D 12 on Windows, Vulkan on Linux,
Metal on macOS. Choose another in **Options → Graphics → Graphics API** or
**Settings → Graphics**, then restart. One that cannot be started falls back to
the automatic choice. If one starts but misbehaves, set `backend = auto` under
`[render]` in `reipan.ini`, or start ReiPan once with `SDL_GPU_DRIVER` set to
`direct3d12`, `vulkan` or `metal`.

## Camera and controls

**Options → Camera → Camera view** chooses how the rooms are seen: the game's own
**Fixed** cameras, **Over the shoulder**, or **First person**. In first person the left
stick (WASD) steps and the right stick or the mouse looks around; R3 looks
straight ahead again. The view stays on through doors. Events, the Camera Obscura
and ladders keep their own cameras, and the view comes back after them.

The mouse works the Camera Obscura: the right button raises it (held or toggled),
the left takes the photo, the middle one fires the lens and the wheel changes the
film. **Options → Bindings** takes keys, any of the five mouse buttons and the wheel; a
button bound there does what it is bound to in place of its camera action. The menus take
WASD beside the arrow keys. During play the cursor hides after three seconds without
moving.

**Fast movement**, in the debug overlay (F1) under Assists, walks and runs four times as
fast. It is not saved.

## Gyro aiming

While the Camera Obscura is raised, a controller with a gyro (DualShock 4,
DualSense, Switch Pro, Steam Controller, ...) aims it by being turned, alongside
the stick and the mouse. It is on by default; **Options → Controls → Gyro** sets
the sensitivity, yaw or roll to turn, and the inversions. The gyro's drift is
learned whenever the controller lies still with the Camera Obscura down.

## Trigger rumble

A controller with motors behind its triggers (Xbox One and later) also plays there
what the rumble is for: heartbeats, blows, a ghost's grip, thunder and the
cutscenes. The grips shake as the game asks, and any other controller behaves as
before. It is on by default; **Options → Controls → Rumble** sets the strengths,
tests each motor, and can add the Camera Obscura (the shutter, the charge and
shutter chances), which the original does not shake for. A controller that Steam
Input stands in for only has its grips.

**Options → Game → Minimap** keeps a small map of the rooms around you in the
corner of the screen. It is off by default.

## Japanese voices (undub)

With your own copy of the Japanese release, Zero: Shisei no Koe (SLPS-25544),
ReiPan plays its voices, sound effects and movies in place of the European
ones, and keeps the European text and captions. Choose the Japanese disc in
**Options → Special → Japanese disc** -- a disc image (.iso), or IMG_BD.BIN
copied from it with ZERO3.FHD beside it -- which also switches the undub on;
**Japanese voices** turns it off and on again. Both apply the next time ReiPan
starts, and the note under them says what is playing. The captions of the
spoken lines are timed to the Japanese recordings
(`tools/undub_captions.py` made the table they use).

## PS2 save transfer

Open **Settings → PS2 save transfer…** to transfer European, US or Japanese
gameplay saves. Choose the target region when exporting. For European PS2 saves,
select the original game's PAL/60 Hz timing so mission time records remain correct.

Import from an extracted save folder, an 8 MB memory card, or a PSU/MAX/XPS/SPS/CBS
archive. Select saves and assign their destination slots. Export formats are:

- **ECC (.ps2):** a memory card with spare/ECC bytes, for PCSX2.
- **Raw (.bin):** an 8 MB card without ECC bytes, for OPL.
- **PSU (.psu):** an EMS archive, for uLaunchELF and PS2 save-transfer tools.
- **MAX (.max):** an Action Replay MAX archive.
- **XPS/SPS (.xps/.sps):** an X-Port V2 / SharkPort archive.
- **CBS (.cbs):** a CodeBreaker archive.
- **Extracted folder:** the game's save files, for tools that accept folders.

Archives contain this game's selected saves, not an entire memory card. Card
exports create a blank card populated with the selected saves. Choosing a format
opens its picker; confirming the destination exports immediately. Missing
extensions are added automatically; existing output files/folders are refused.
Imports replace only the selected destination slots. Load imported saves normally
afterward, and close the game's save/load screen before transferring.

Unavailable saves remain visible with an explanation; other valid slots can still
be transferred. Regional script differences can prevent transferring an active
scene or conversation. The extra US/Japanese Trailer unlock has no European
equivalent and is left unobtained when exporting from ReiPan.

## Font texture replacements

Redraw or upscale the PNGs uniformly up to 4×, preserving glyph layout, colours
and transparency. Copy the hash-named directory into `resources/fonts/` beside
the executable and restart. Enable **HD fonts (if available)** in Renderer or
**Use HD Fonts when available** in Game options. Missing or unmatched files
fall back to the original fonts.
