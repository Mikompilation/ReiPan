# 60 fps and unlocked fps with no frame interpolation: analysis

Written 2026-12-24 from reading ReiPan (`106674b` plus the uncommitted camera / input work) and MioPan
(`d376e0d`). **Stages 0 to 8 are built** (below), and the old
interpolation is gone. Paths are relative to `src/`; MioPan's
are relative to `../MioPan/zero_rom/zero2np/src/`.

## Conclusion

1. It is feasible, and FF3 is a better starting point than FF2. FF3 already runs its player, ghosts and
   motions on fractional steps, for PAL and for Miku's slow mode.
2. **MioPan's result does not meet a zero-interpolation rule.** Its clock, input, replay and redraw layers do,
   and should be ported. Its way of filling the ticks in between blends two states, and should not be.
3. Recommended: keep the ROM's 30 Hz tick as the only state that lasts, and compute each shown frame by
   running the game's own movement code from the last whole tick by the exact fraction of time passed.
4. The clock, input, player, cameras and ghosts are moderate work. **Effects are the bulk**: about 27,000
   lines with almost no step scaling.

## What "no interpolation" means here

No shown frame, or part of one, is made by mixing two other frames or two whole-tick states.

- Sampling an animation or cutscene curve at a fractional time is allowed. That is how the ROM itself plays
  them (`BmdMotion::Pose()`, `graphics/motion/motion.c:689`; the PAL path of `FodNextFrame()`).
- The ROM's own crossfade between two motions (`BmdMotion::BlendPose()`) is allowed: it is game content.
- Anything not converted yet repeats its last 30 Hz picture. It is never smoothed.

## Before this work

- `WaitVBlank()` (`system/os/system.c:732`) waits two fields a tick: 30 fps (25 in PAL).
- Options > Framerate > Unlocked was all interpolation: three extra presents, a blended camera, and geometry
  blended between the last two ticks. Removed in stage 8.
- A tick is `IngameMain()` (logic) then `IngameDrawSub()` (drawing), `ingame/story_main.c:260`.
- Drawing is not pure: ghosts are posed and stepped by it (`EnemyDrawOne()` -> `EnemyMotionWorkOne()`,
  `ingame/enemy/ene_main.c:307`), and effects move by being drawn.

## What MioPan does, sorted by the rule

| Piece | How | Zero interpolation? |
|---|---|---|
| Step clock (`miopan_step`) | tells a tick its share of an original frame | yes |
| Input latching (`pad.c`) | presses count on whole frames, sticks and mouse are fresh | yes |
| Record / replay / state log / draw check | proves 60 Hz state equals 30 Hz state | yes |
| Save and put back drawing state (`miopan_redraw`) | a frame can be drawn again without side effects | yes |
| Finder, first and third person cameras | placed at the current moment by a share of the turn | yes |
| Mio, Mayu, ghosts, game cameras (`miopan_forecast`) | runs a **whole** frame ahead, then slerps bones and lerps position and camera back by the share | **no** |
| Cloth, hair | lerps vertices between two results | **no** |
| Effects, HUD (`RendererBlendAhead`) | draws this frame and the next, pairs sprites by looks, moves them part way | **no** |
| Furniture | carries on its last steady movement | no: extrapolated from past matrices |
| Cutscenes | camera and lights sampled at the time; people posed at both frames and blended | partly |
| Displays that are no multiple of 60 (144, 165 Hz) | presenter thread interpolates the gap | **no** |

MioPan's plan calls the forecast "not frame interpolation: nothing is shown late". That is true of the delay.
The picture is still a blend of two states.

For straight-line movement the two methods give the same number: `pos + move * p` equals a lerp towards the
forecast. Do not expect Rei's walk to look different from MioPan's. The real gains of the native way are:

- no guessing: no sprite pairing, no "is this a cut" thresholds (300 units, 30 degrees);
- curves, turns, wall contact, easing and cloth are right at the moment shown;
- any refresh rate, not only multiples of 60;
- a tick in between draws once. MioPan draws twice, which is the reason it gives for not reaching 240 Hz in ordinary rooms.

MioPan lists as not checked: playing it by hand, PAL, and VRR. Treat it as proven by replay, not by play.

## What FF3 already has

Rough search hits, comments stripped, platform code excluded. Not a work list.

| | step-aware sites, ReiPan | the same, MioPan |
|---|---|---|
| all game code | 310 | 68 |
| motion / models | 12 | 0 |
| player | 51 | 11 |
| enemy | 47 | 16 |
| photo / finder | 52 | 0 |
| **effects** | **19 (in 27,000 lines)** | 1 |

- **`GetFrameTimeScale()`** (`system/os/system.c:432`): 1.0, or 1.2 in PAL. FF2 has nothing like it.
- **`PlyrGaugeTimeStep()`** (`ingame/plyr/plyr_gauge.c:210`): the player's step, 0.67 in Miku's slow mode and
  0.6 in another state. It scales root movement, turning and motion speed in `PlyrMoveUpdate()`.
- **`ENE_WRK::step`** (`ene_main.c:1821`): the same for each ghost: motion, turn, script waits.
- **`Motion::frame`** is a float, and `Pose()` samples between keys. Root movement is a per-frame table times
  the step (`CharRmdData::GetMove()`), so parts of a frame add up to exactly the whole.
- Cloth forces are already scaled by the step (`ClothMotion::Calc()`).
- `SceneCutTimingGet()` lists the cutscene cuts, for PAL. It is a ready-made guard for all rates.

So the ROM ships with these systems running at 0.67 of a step. That is strong evidence they tolerate it.

## Design

**One lasting state, exact views of it.** Time is counted in original frames (OF, two fields). For a picture
due at time `n + p`, with `0 <= p < 1`:

1. If `n` has been reached, run the ROM's whole tick, unchanged. Save what it left: state `S(n)`.
2. From `S(n)`, run only the movement code with a step of `p`, on the stick and mouse as they are now.
3. Draw that. Put `S(n)` back.

| | `S(n)` + partial step (recommended) | Commit every small step |
|---|---|---|
| State against 30 Hz | bit for bit equal, testable | differs; can only be tested by tolerance |
| Timers, scripts, random rolls | untouched | 670-odd counters to sort into gated or scaled |
| Errors in converted code | last one picture | add up |
| Wall sliding, damage timing | as the ROM | change with the frame rate |
| Input | shown at once; the game acts on it at the next whole tick | the same if logic is gated |
| Cost | steps from `S(n)` are thrown away | none wasted |

What stays at 30 decisions a second: AI, events, timers, damage, random rolls. They are counted in frames, so
running them faster would change the game. If the stick moves inside a frame, the frame ends slightly away
from where the last picture had it, by at most that frame's change. MioPan has the same property.

### Rules for a partial step

| ROM code | In a partial step |
|---|---|
| `pos += v` | `pos += v * p` |
| `x += (to - x) * k` or `/ n` | `StepEase(k)` = `1 - pow(1 - k, p)` |
| `v *= k` | `StepDecay(k)` = `pow(k, p)` |
| `cnt++` used by drawing | draw with `cnt + p` |
| `if (cnt == N)`, random, sound, load, rumble | does not run |

At `p = 1` every helper returns the original value exactly.

### Traps found while reading

- **Do not multiply `GetFrameTimeScale()` by the share.** Of its call sites, 29 divide by it to turn a duration
  into a frame count (`30.0f / GetFrameTimeScale()`). They would become twice as long at 60. Scale at
  `PlyrGaugeTimeStep()` and `ENE_WRK::step`, only inside a partial step. Its multiplying uses are done singly.
- **Do not scale twice.** Motion speed is set from the player's step and then read back by `Motion::GetStep()`.
- **Pose comes before Step.** `BoneMotion::Update()` poses, then advances, so in `S(n)` the frame counter is
  already on the next frame. A partial pose samples `frame - (1 - p) * step` and must not call `Step()`.
- **Drawing has the same split.** Code that moves then draws starts from the state after the frame; code
  that draws then moves starts from the state before it. Each effect has to be sorted into one or the other.
- **Easing is mostly unscaled**: head and eye tracking (`CharWatchControl::Update()`), and the new
  over-the-shoulder camera's `kRecenterRate`, `kAutoFollowRate`, `kShoulderPullRate`, `kGuideRate`.
- **Cloth** moves by a stored per-tick difference, with two constraint passes and damping. Move, force and
  constraint strength all need `p`, or it jumps right after a whole tick. The result is thrown away, so it
  cannot blow up over time.
- **Feedback effects** (blur, ghost trails, `LocalCopyLtoL` captures) read the previous picture. The capture is
  refreshed on whole ticks only, or trails get shorter as the rate rises.
- **`sys_wrk.count`** picks the frame buffer nearly everywhere. As a clock it is used by the ghosts' paralysis
  start times (`mahi_start`); that must count original frames.

### Clock and unlocked rate

- Each tick aims at the time its picture will be shown, so `p` is whatever that works out to. 60, 90, 120, 144,
  165, 240 and VRR are one case, with no beats and no presenter thread.
- Where the rate is a multiple of 30, whole ticks land on a picture (`p = 0`) and cost one draw.
- Elsewhere, the picture after a whole tick is already past it. The whole tick's own drawing must still run
  to advance the effects, with its draw list dropped, and then the shown one runs. **That tick draws twice.**
- Port MioPan's rate chooser (`miopan_rate`): the fastest even rate the last second of ticks would have fitted.
- Only listed phases run fast (`GPhaseRunsFine()`). The rest keep 30 as today, and phase changes fall on whole
  ticks. `one_func[]` in `main/gphase.c` is the single place to hook.
- Native mode turns off extra presents, camera blending and geometry blending. Once it covers play, that code
  and its two settings can be deleted.

### Cost

Measured at real speed with `replay.py time` (Release build, Core Ultra 7 155H laptop, 640x448 window, no
interpolation). Milliseconds on the game thread in normal play, median / 95th percentile:

| Room | `IngameMain` | `IngameDrawSub` | Renderer's end of frame | One more picture | Whole tick |
|---|---|---|---|---|---|
| Manor, after the cutscene (area 5, ch. 2) | 0.08 / 0.09 | 2.49 / 3.25 | 1.67 / 1.96 | 4.17 / 5.11 | 4.31 / 5.39 |
| Rei's house (area 47, ch. 5) | 0.09 / 0.14 | 2.08 / 3.50 | 1.44 / 1.90 | 3.57 / 5.09 | 3.74 / 5.28 |
| Manor (area 1, ch. 1) | 0.07 / 0.11 | 1.45 / 2.87 | 0.89 / 1.31 | 2.37 / 4.09 | 2.52 / 4.25 |
| Ghosts (area 8, ch. 7) | 0.08 / 0.12 | 1.32 / 2.43 | 0.89 / 1.28 | 2.25 / 3.40 | 2.40 / 3.58 |
| Ghost (area 5, ch. 7) | 0.08 / 0.11 | 0.72 / 1.50 | 0.87 / 1.11 | 1.63 / 2.41 | 1.77 / 2.58 |

**Logic is 2 to 5% of a tick; drawing and presenting are nearly all of the rest.** So:

- Running the movement code for every picture costs next to nothing. The price is one more drawing.
- A tick that has to draw twice costs a second `IngameDrawSub`, but not a second end of frame.
- Part of what `IngameDrawSub` costs is posing and stepping models and effects, which it does itself.

From the 95th percentiles (picture; and one with a second `IngameDrawSub` on top):

| Rate | Time a picture | Expected in these rooms |
|---|---|---|
| 60 / 90 | 16.7 / 11.1 ms | fits, drawing twice included |
| 120 | 8.3 ms | fits; drawing twice takes up to about 8.6 ms |
| 144 / 165 | 6.9 / 6.1 ms | single pictures fit; drawing twice does not always |
| 240 | 4.2 ms | median fits, the slow 5% do not; drawing twice does not |

Slow ticks exist: 1 in 100 took 3 to 11 ms, and the worst were 10 to 39 ms. Their cause was not looked into.
Not measured: the graphics card's own time, higher resolutions, an actual fight, slower machines, the Steam Deck.
Playbacks are silent, so the sound commands' cost is missing. An earlier figure for the living room, 5.6 ms
(`a075a67`), came from other settings.

## Stages

Each lands alone, with Original as the default.

| | Work | From MioPan | Done when |
|---|---|---|---|
| 0 (built) | Replay, state log, comparison; logic / draw timing | `miopan/replay/`, `tools/replay/` nearly as is; the state list is FF3's save blocks | two 30 Hz replays match on every tick |
| 1 (built) | Clock, phase list (empty), step helpers | `miopan_step`, with `p` free instead of beats | replays equal to stage 0 |
| 2 (built) | Input: presses by whole tick, sticks and look fresh | `system/pad/pad.c`, `miopan_input.cpp` | replays equal; no press lost or doubled |
| 3 (built) | Save / put back, draw check; normal play drawn at 60, all still moving at 30 | `miopan_redraw`, `miopan_drawcheck` | redraws change no variable; nothing flickers |
| 4 (built) | Rei, Miku, Kei; map, finder and over-the-shoulder cameras; flashlight | side-effect guards only, **not** the blends | 60 Hz state equal to 30; you play it and judge |
| 5 (built) | Ghosts, NPCs, cat, flying creatures, cloth, hair, chains, furniture | the same | the same, with fights |
| 6 (built) | Effects, file by file, most visible first; HUD, fades | nothing: MioPan blends sprites here | each effect sorted, converted, checked |
| 7 (built) | Doors, damage, photo, messages, cutscenes | nothing: cutscenes are read at a fraction | replays equal in each phase |
| 8 (built, but for the display's own clock) | Any refresh rate, rate chooser, delete interpolation | `miopan_rate` | even pacing at 60, 90, 120, 144 and 240 |

Stage 6 order: flashlight and dust, ghost aura and filament, candles, water and rain, then the rest.

Stages 0 to 4 give the most for the effort: 60 fps movement, camera and aiming. **Stage 4 is the point to stop
and decide**, because stage 6 costs more than everything before it.

FF3 work with no MioPan counterpart: three player characters, NPC acts, the cat, the slow mode on top of
the partial step, `ModelCcs` chains, rail cameras, and singletons on the C++ heap (needs the by-pointer form
of the save list, and care when one is freed).

## Risks

| Risk | Answer |
|---|---|
| A variable missing from the save list leaks into the game | the draw check compares all variables and memory around each redraw; run it in every stage |
| Effects never fully converted | unconverted ones stay at 30, visibly; keep a list in this file |
| Mixed rates look worse than 30 for a while | keep it an experimental setting until stage 6 covers normal rooms |
| Partial steps cost more than expected | drawing is nearly the whole tick, so only what makes a picture dearer matters; the rate chooser drops the rate, not the game speed |
| PAL (25 fps, 1.2 scale) breaks quietly | replay both video modes from stage 1. MioPan never ran PAL |

## Stage 0: the safety net

`src/reipan/replay/` (how it works: `reipan_replay.h`) and `tools/replay/` (how to use it: `replay.py`).

    cd tools/replay
    python replay.py record house --warp chapter=2,tp=0 --script scripts/walk.txt --ticks 1200 --fast
    python replay.py check house --fast     two playbacks against each other and the recording
    python replay.py time house             timings at real speed

`--data` (or `REIPAN_DATA_DIR`) names the game's folder or disc image. Without `--script` you play it yourself.

- The log has 352 columns a tick: phase, pad, Rei, camera, 16 ghosts, and a hash of each of the 60 save blocks.
- Hashes must know where host pointers are, and they are listed by field in `reipan_statelog.cpp`
  (`GhostPointers`, `SavePointers`). Guessing by value failed: two pad counters side by side look like a
  pointer. A pointer added to a hashed struct shows as a difference; list it there.
- Windows loads one program file at the same address until it restarts, so two runs of it can agree on an
  address in the log. `check` makes its second playback with a renamed copy, which lands elsewhere. That found
  `MAP_LBUFF::put`, which stage 0 had missed.
- While recording or replaying, files load only between ticks (`FileLoadReplayBarrier`), and playbacks are
  silent.
- Not recorded: the pointer in menus, the Debug windows, settings changed during the run.
- Not logged: effects, model poses, and anything else outside those columns. A pass says nothing about them,
  nor about the picture.

Checked: the recording and two playbacks agree on every tick and column in five runs (chapter 1; Rei's house in
chapter 2, with a cutscene; the house in chapter 5; areas 5 and 8 in chapter 7, with ghosts). Changing one
recorded pad report, or the random seed, is reported from the tick it happens.
PAL was added in stage 1: `--warp ...,pal=1`, two runs (chapter 2; area 8 in chapter 7).
**The chapter 7 runs (`ghost`, `ghost5`, `palghost`) show a black screen**: the warp leaves Rei outside every room.
Their logs count, their pictures and the timings taken in them (here and in stage 3) do not. Found in stage 4.
Not covered yet: the camera and photos, taking damage, movies.

## Stage 1: the clock

`src/reipan/os/reipan_step.h` and `.cpp`; they know nothing of the game, and `tools/replay/step_test.cpp` tests
them alone.

- **`ReiPan_StepPlan(due, frame, fine)`** says what the next picture needs: whether to run a whole tick, and how
  much of a partial step to draw after it. Never more than one whole tick a picture; time lost beyond that is
  dropped, so the game slows down as it always did.
- A picture within 1/128 of a frame (0.26 ms) of a whole tick is taken for it, and the clock moves over. So a
  59.94 Hz display draws once a picture, with the game at 0.999 of its speed. The limit is under 1%.
- **Helpers for game code**: `ReiPan_StepShare`, `StepEase`, `StepDecay`, `StepCount`, `StepIsPartial`, and
  `StepFrames` for time measured with `sys_wrk.count`. In a whole tick they return their argument to the bit.
- **`GPhaseRunsFine()`** (`main/gphase.c`) holds the phase list. It was empty until stage 3.
- `SendDMAMain()` keeps the clock, not `WaitVBlank()`: `ChangeVideoMode()` calls the latter twenty times.

Share of whole ticks that need a second drawing, from the test:

| Display | 60 / 90 / 120 / 240 | 50 | 75 | 100 | 144 | 165 |
|---|---|---|---|---|---|---|
| NTSC (30) | 0% | 67% | 50% | 67% | 80% | 50% |
| PAL (25) | 80% | 0% | 0% | 0% | 75% | 80% |

Checked: the five stage 0 recordings give the same log with and without the clock's calls, and both PAL runs repeat.
A tick still lasts 33.2 ms in NTSC and 39.9 ms in PAL.

## Stage 2: input

Whole ticks read input as before. Around a partial step the frame loop will call `PadBeginPartial()` and
`PadEndPartial()` (`system/pad/pad.c`), inside `ReiPan_StepBeginPartial()` / `EndPartial()`. In between:

| | In a partial step |
|---|---|
| Sticks | as they are now. Keys that push a stick: the walk at once, the slower aim by the part |
| Mouse and gyro look | the whole travel since the last tick, as a peek: the next tick still gets all of it. **Do not multiply by the share** |
| Buttons | as the last tick left them. No press, no repeat, no release; hold counts read one higher |
| Rumble, look requests, everything in `pad_wrk` | dropped or put back |

- **`ReiPan_PressLatch`** (`reipan/io/reipan_press_latch.h`) keeps presses seen in between for the next tick. A tap
  shorter than a tick is told once. A button let go and pressed again within a tick is told as up, then down a
  tick later. With no reads in between it changes nothing.
- A playback has no reads in between: sticks stay as the tick's and looks are 0. A partial step records nothing.
- Two faults that already happened at 30 fps are fixed in `reipan_mouse_actions.cpp`: a mouse click shorter than a
  tick did not fire the shutter, and in hold mode a quick let-go-and-press lowered the camera though it was held.

Checked by `tools/replay/input_test.py`, which runs the real input files on a made-up gamepad, mouse and gyro: with
1, 2, 4 and 8 reads a tick, every press arrived once and all mouse and gyro travel arrived once. In the game, a
temporary build that read input three more times after every tick gave the same logs. Not tried with real devices.

For stage 3: events reach the mouse and gyro code when the renderer begins a picture (`PumpEvents()`), so
`ReiPan_RendererBeginFrame()` has to come before `PadBeginPartial()`.

## Stage 3: pictures between the ticks

Normal play (phase 32) can be drawn at any rate from 30 to 360 pictures a second. In this stage nothing moved between
ticks: each such picture was the last tick's, drawn again by the game's own code. Off by default. Set `picture_rate`
under `[smoothing]` in `reipan.ini` (`-1`: the display's own rate), or use Options > Framerate or Framerate in the overlay.

### Going back instead of a save list

MioPan lists the variables to save. Here **all of the game's memory** goes back (`reipan/os/reipan_rewind.h`):

- **M**, the mark, is taken in `one_Story_Normal()` between `IngameMain` and `IngameDrawSub`. A picture goes back to
  M, draws, and then everything is put to **E**, the end of the tick. From M because drawing moves effects on and uses
  up one-frame requests: drawn from E, those would flicker.
- Covered: the emulated EE memory, the game's `new` (a heap of its own), its static variables (the linker keeps
  them between two marker files, see `CMakeLists.txt`), the scratchpad and the random numbers. Windows tells which
  pages were written, so about 600 KB is copied besides the 1.5 MB of statics.
- **Not** covered: `src/reipan`, `src/sdk`, `src/system/iop`, GS memory, the graphics card. Code there that a
  drawing calls must not keep anything that adds up.
- Sound commands and loader requests made by a repeat vanish: the first are only a queue in game memory, the second
  are refused in `fileload.c`.
- A file being loaded lands in game memory in one go, under `ReiPan_RewindLock()`. Lock order: that one, then the
  loader's; the heap's own last.
- **Windows only.** Elsewhere `ReiPan_RewindWorks()` says no and the setting does nothing. Linux (Steam Deck) needs
  the written pages some other way: soft-dirty bits, userfaultfd, or `mprotect`.

### On the graphics card

- **Captures** (`ReiPan_RendererBeginTick`, `BeginRepeat`, `EndRepeat`): blurs read what the last tick kept and then
  keep their own. Each slot has the contents from before the tick and after it; textures are swapped, not copied.
- **The picture before the tick** (`g_prior_texture`): a fade captures the frame before anything is drawn, which is
  the picture last shown. A repeat gets the same one back, and the next tick gets this tick's own, not the one shown
  in between (`g_own_texture`; added in stage 4, where a glow in the viewfinder ran one step ahead). With MSAA the frame starts by drawing it, because a
  multisampled target need not still hold it.

### The loop

`GameSystemPicture()` (`main/main.c`) runs a whole tick, a picture between two, or both. When both, the tick's own
drawing is not shown and the picture takes its place. Pictures that cannot be ready are left out (stage 8); the clock never waits, so
the game keeps its speed. No pictures in between during a phase change, or while a movie plays (the decoder is not in
game memory).

### Checks

    python tools/replay/replay.py play NAME --fast --rate 60 --pictures [--msaa 4]
    python tools/replay/compare.py build/replays/NAME.record.tsv build/replays/NAME.play.tsv
    python tools/replay/pictures.py build/replays/NAME.play.pictures.tsv
    python tools/replay/replay.py time NAME --rate 144

`--pictures` compares each picture with its tick's, pixel by pixel. From stage 4 on, what has been given movement
differs; anything else that does is a flicker.

- All seven recordings, and new ones through the menu and with a movie on the sky, give the same log with pictures in
  between as without: 60 for all, and a selection at 45, 48, 50, 90 and 144.
- Every picture equals its tick's, also with 4x MSAA, and with ticks whose own drawing is dropped.
- In `ch1`, every tick's picture in play equals the one with the setting off. With MSAA they are off by up to 3 of 255.
- A temporary build compared all covered memory before and after about 5,400 pictures (`house` at 90, `ghost` at 45):
  no byte differed.
- Replays hold the file loader between ticks, so live play was tried apart: two minutes at 144 with a temporary build
  loading four files without a break into game memory. 11,392 loads, none damaged.
- Cost on the development machine, a ghost fight at 640x448: about 3 ms a picture, 0.9 of it copying. A tick still
  lasts 33.3 ms on average at 60, 144 and 240.

Not tried: a real screen with someone watching, a projector's film, a room with the camera's photo phase in between,
anything but Windows. A script cannot drive the port's pause screen.

## Stage 4: Rei, the cameras, the flashlight

They move in every picture; the setting is stage 3's (`picture_rate`, off by default). `IngameMainBetween()`
(`ingame/ingame.c`) runs before a picture in between is drawn: Rei (`PlayerMainBetween()`), then the camera. Both start
from E's state through the rewind to M, since the logic has already run at M.

### The moving scope

`ReiPan_StepMoveBegin()` / `End()` stand around that call, and **only inside them** do `StepEase`, `StepDecay`,
`StepCount`, `StepOver` and `StepFollow` go by the share. Drawing starts from before the tick's own drawing, so it has to
do whole steps, also in a partial step. In code that runs in both, multiply by `ReiPan_StepMove()`, not `StepShare()`.

### How each part moves

| Part | How |
|---|---|
| Her step | scaled in one place, `PlyrGaugeTimeStep()`. `PlyrGaugeTickStep()` is the whole tick's, for comparing with counters |
| Pose | `BoneMotion::PoseBetween()` samples the last pose's frame plus the step (Pose comes before Step). The ROM's own blends likewise. A motion started since (`set`) is posed as it is |
| Walls | get the whole step; she goes the share of what they leave (`PlyrMapPosShare()`). Given a part, a corner pushes her back and forth: up to 0.2 units |
| Turning after the stick | the share of the turn left from the tick, plus all that the stick has turned since |
| The stick's 1 degree dead band | goes by the share; whole, a slow turn stood still in three pictures of four |
| Viewfinder | stick turn by the share, mouse and gyro in full; zoom, sway and quake by the share |
| Rail and stance cameras | ease by the share. Event cameras: their path at a fractional frame |
| Over the shoulder, first person | every rate by the share. The pivot uses `StepFollow`: easing after something that itself moves would fall back and catch up in every tick. The module is outside the rewind, so `ReiPan_OverShoulderKeep()` / `PutBack()` save it |
| Flashlight | follows from her hand and the camera |

### What stays at 30 after stage 4

What stage 5 moves (below); effects and HUD; doors, ladders, damage and death, but for the motion playing on; the tattoo event's camera; anything
outside phase 32.

### Checks

    python tools/replay/replay.py record cam --warp chapter=1,fill=1 --script tools/replay/scripts/cameras.txt \
        --ticks 1700 --fast --rate 120 --motion [--set over_shoulder_camera.enabled=1]
    python tools/replay/motion.py build/replays/cam.record.motion.tsv [--worst 5]

`--motion` logs where she, the camera, the light and five joints are in every picture. `motion.py` says how many
pictures lie on the way from their tick to the next (within 0.25 of the step). Some do not and should not: motion
changes, event turns, cuts, a script's stick or button that changes at the tick, the turning point of a swing.

- State: all seven recordings give the same log at 120 and 144 as without pictures in between; `house`, `ch1`, `ch5`
  and `palghost` also at 90, a run with Miku at 144.
- Movement, `cam` in chapter 1 at 120, the game's cameras and the viewfinder: her place 2631 of 2658 pictures on the
  way, camera 1743 of 1773, light 2801 of 2838. Over the shoulder and in first person 98 and 99% of the camera's. Every
  kind of exception that was looked at was one of those named above.
- The ticks' own pictures are the same colours with the setting on and off: `cam` (90), `eyes` and `ch1` (60)
  exactly; bursts in `house` differ in alpha only; `ots` by 1 of 255 in five pixels; 4x MSAA by up to 3 of 255.
  (One tick of each was looked at for the last three.) `--save TICK` keeps a tick's picture and the one after it.
- Cost in `cam`, 640x448: 4.3 ms a picture in between at 60, 1 of it copying. A tick lasts 33.3 to 33.4 ms at 60,
  144 and 240.
- `step_test` and `input_test.py` pass. A normal launch ran at 144 for 45 s of play in Rei's house, standing.

Found on the way, not from this work: looking out of the room into black, the viewfinder's glow builds up to white, at
30 as well.

Not tried: anyone watching it move on a screen; a real gamepad or mouse; a visible ghost, a fight, damage or a door
crossing while someone looks; crawling and peeping; Kei (the
chapter 6 warp turns her back into Rei); anything but Windows.

## Stage 5: ghosts, NPCs, the cat, flies, cloth, hair, chains, furniture

Same setting, same moving scope. Two kinds of thing, by where the ROM moves them:

- **In the logic** (NPCs, the cat, flies): at M the tick's step is done. `IngameMainBetween()` adds the share `p`.
- **In the drawing** (ghosts, furniture, accessories): at M it is not. The picture does the tick's whole step as it
  draws, as the tick did, then a second update inside a moving scope: `1 + p`.

| Part | How |
|---|---|
| Ghosts | `EnemyMotionBetween()` (`ene_main.c`), from `EnemyMotionWorkOne()`: pose, turn and the motion's move, `ene->step` times `p`. A move its script makes itself (rise, glide, circle) is noted by `EneGlideSet()` and goes on by `p`. A linked ghost goes as far as its leader, which is moved first whatever the drawing order |
| NPCs | drawn by the ROM where they stood before their move, so a picture has them `p` of the way through a move already made |
| Cat | pose and watch; it has no other movement |
| Flies | `FlyMoveBetween()`: the next step from the same curves. One that hovers (`FLY_STA_STOP`) gets its step and turn whole, since each tick starts from the same place |
| Faces, blinks | `VertexMotion::UpdateBetween()`: the shape's own weights at a fractional frame |
| Hair | `ShpPhysicsMotion`: the bone's way is a share already; the spring's velocity and constant force go by `p` |
| Cloth | `ClothMotion::Calc()`: one real step with movement, wind, gravity **and the links' pull** by `p`. Not `StepEase` for the links: they must cancel gravity out where a whole step does, or what hangs sags by 0.1 in between and shimmers |
| Chains | `ModelCcs::Update()`: movement by `p`, weight and links whole (the links are solved fully, so only that is still at rest) |
| Furniture | `MapPutDraw()`, `CMapDBuff::Draw()`: a second `SetMatrix`, if `MovesBetween()` says anything in it moves |
| Accessories | `AcsModel::StepBetween()` steps them before the wearer moves. None with cloth or chains was met |

Cloth and chains are simulated on from the tick and the result thrown away; nothing is blended between two results.
No dice are thrown in between: gusts keep the last tick's strength, half of it for cloth.

`char_model_sub.c`'s blink called the host's `rand()`, the only such call left, so blinks came at other moments at
other rates. It is `ReiPan_Rand()` now, which shifts the game's random stream: **recordings from before stage 5
no longer play back**.

### What stays at 30 after stage 5

Effects (aura, filament, dust, butterflies, lanterns) and HUD; a ghost's fading, and its place in a mirror; doors
opening, ladders, damage, death, a ghost's hold; the tattoo event's camera; anything outside phase 32.

### Checks

`--motion` also writes `<log>.parts`: joints of ghosts, NPCs and cat, flies, points of cloth, hair and chains.
`motion.py` lists them by kind. To get a ghost on screen: `--warp chapter=1 --event jump:N`, one of
143, 217, 220 (cloth), 272 and 157 (chains), 474 (NPC), 418 (cat), 618 and 719 (a ghost that attacks), 847 and 1003 (several ghosts),
with `scripts/wander.txt`.

- State: 17 recordings made at 30 give the same log at 144 (chapters 1 and 5, PAL, all three cameras, ten events from the
  list above), six of them also at 60. The hits are from
  recordings made before the blink fix: Rei was hit in 618 (same log at 30, 60 and 144) and in 719 (at 120). In the ones
  made since, she is not.
- Movement at 120: 96 to 99% of the ghosts' joints on the way, all of the NPC's and the cat's. The rest are motion changes
  and teleports, which are not spread out. Cloth is off by 0.02 units or less in the middle case, 0.16 or less in 95%. Chains at
  rest do not move at all; while Rei walks into one they can be off by a whole step.
- Pictures (618): every tick's own picture after loading is the same at 30 and 120, about 1,280 of them.
- A tick lasts 33.33 ms at 60 and 144 in 618 and 1003, 33.34 at 240 in 719.
- Flies: nobody launches one in these runs. A temporary build made three ghosts do it: same state at 30 and 120, 99.9% on the way.

Found on the way, not from this work: `PlyrCameraPlyrPush()` and `CatPlyrHitCheck()` turned a matrix by two angles nobody
sets. The PS2 has no NaN; here Rei's position became one in about half the runs in which she bumped into an NPC. They are 0 now.

Not tried: anyone watching it move on a screen; accessories with cloth; the gliding and circling ghosts of `EJobM0B` / `M0C`;
Kei; anything but Windows.

## Stage 6: effects, HUD, fades

Same setting. A picture between two ticks redoes the tick's own drawing step first, so an effect is one of two kinds:

- **Moves, then draws**: after its step, a further part `p` of one before it draws.
- **Draws, then moves**: draws its state moved on by `p`.

`ReiPan_StepAhead()` is that `p` (0 in a tick), usable anywhere; `EffAhead()` / `EffOthAhead()` are 0 while
`eff_wrk.stop_flg` holds the effects. All of it is thrown away with the rest of the picture. A further part throws no
dice, starts no event, sound or load, and takes no copy of the screen.

| Part | How |
|---|---|
| Dust, grain, fades, flashes, negative, screen warps | phase or envelope at `cnt + p` |
| Flashlight flare | its level by the share, in `IngameMainBetween()` |
| Ghosts | aura phase; `EnemyMotionBetween()` puts the deforms' anchor where the joint went, towards the picture's camera |
| Hits | bloom by the particle's own speed; flight home at a part of its clock step; flashes, blur and contrast curves at `cnt + p` |
| Candles, torches, sparks, lamps, lanterns, burning seals, light shafts, haze | position by own velocity, size and alpha curves at `cnt + p` |
| Water | `EffectWaterFlowBetween()`: the scroll by the share |
| Drips | `EffDrip::Between()`: falls on, stops at the floor, does not splash |
| Butterflies | `EffectButterflyBetween()`: the turn and the move its next update makes with the velocity it has; wingbeat as furniture |
| HUD | `PHOTO_MODE_WRK::Between()`: filament, HP, lens, charge, damage numbers, markers, panel. A marker's aim stays one tick behind the camera, as in FF3, and goes on by the camera's own move |
| Photo objects' glow | `PhotoObjBetween()`: fades by the part; the deforms' point by the camera's own move, as a marker's aim |
| Candle display | `CandleControl::DrawAhead()`: the state's curves once more at its clock + `p`; only a tick changes state or grade |
| Memo notice, chapter card | fades at `cnt + p` |

### What stays at 30 after stage 6

- By nature: film noise, candle flicker, new sparks and other dice; the map-sky movie; thunder.
- By choice: the ribbon behind particles flying home, where a cloud's trail starts, the charge's step fills, copies of the
  screen that feed back into it (cross-fade, large hit).
- Nothing to convert: `finder_view_hud.c` (draws what it is given, no clock), subtitles (lines switch on and off, no fade).
- The fire screen effect while the candle changes: its level goes by the tick.
- Not converted, since no caller was found: `EffRainReq`, `EffDropReq`, `EffAreaPartReq`, `EffFallPartReq`,
  `EffectTorch2BigFreaReq`, `EffectModelAlphaChangeReq`, `EffectManyCandleLoadReq`, `CallBlur2`, `EffEneTimerRearm`,
  `CEffectFinder*`, the two old damage overlays (`SetEneDmgEffect1` / `2`). So FF3 has no rain effect to convert.
- Doors, damage, photo, messages, cutscenes: see stage 7.

### Checks

- State: 13 recordings made at 30 (chapters 1 and 5, PAL, the three cameras, seven events) give the same log at 60, 120
  or 144.
- Most effects are in none of them. A temporary build launched them in `cam`: torches, sparks, butterflies, drips, hit bursts and
  flashes, end bursts, haze, clouds, warps 1 to 8, negative, screen flash. Same state at 30, 60 and 144.
- The ticks' own pictures at 30 are the same as before stage 6 in `cam`, `ch1`, `j217` and `j618`, and the same at 30 and 120
  in `cam`, `j618` and the forced run. Only loading screens differ; they run by the clock.
- Time in 618: 0.1 to 0.3 ms more a picture. A tick lasts 33.3 ms at 60, 144 and 240. At 144 and 240 it starts 4 to 5 ms late
  on average; before stage 6 it was 3.0 and 4.6. Fixed, see stage 8.
- Pictures of a hit burst and of butterflies, two ticks and the ones between: each lies on the way to the next. A torch and warp 7
  were looked at in one pair only.
- **Dice**: the blink check rolled one in every picture between, so all flicker drawn after it changed at the picture
  rate. No state log can show that. `ReiPan_StepMoveBegin()` / `End()` now put the random stream back, and blinks are decided
  by ticks only. Checked in five recordings at 60: the stream at the effects is the tick's in all of 6,978 pictures.
- After that fix, and with the last four parts in (photo glow, candle, memo, chapter card), all of it was run again: 13 recordings at 60 and
  144 give the state of 30; ticks' pictures in `cam`, `ch1`, `j217`, `j618` are the same at 30 and 120 and as before those four, loading
  screens apart. A tick lasts 33.3 ms at 60 and 144; at 240 33.3 once and 33.9 twice: hitches from outside, see stage 8.
- Those four are in no recording: launched in `cam` by a temporary build that logged their values. Each picture's lies between its two ticks',
  except where a fade turns round or the candle changes state. Same state at 30, 60 and 144. Values only, no pictures looked at.
- `ots` and `eyes` need their `--set over_shoulder_camera.enabled=1` (and `.first_person=1`) in playback too, or they differ.
- `<file>.saved.between.png` sorts before `<file>.saved.png`, the tick's.
- `replay.py` drops every `REIPAN_*` variable of the caller, so a temporary build needs another name for its own.

Not tried: anyone watching it move on a screen. Not reached by any run: floating lanterns (areas 0x29, 0x2b, 0x2c were
entered without one drawn), lamps of the blended kind, `EffCandleFlameOneDraw`; not known if one had flowing water.

## Stage 7: doors, damage, photo, messages, cutscenes

A phase now says itself what a picture after its tick is: `IngameBetweenMark(move, draw)` right before it draws; `IngameBetweenDrop()`
takes it back. `GPhaseRunsFine()` lets phases 32, 33, 34, 45 and 89 draw between ticks when one is there and no movie is open.

| Part | How |
|---|---|
| Doors (34) | all eight steps of `DoorMain()`; Rei, camera and door as in play; the light between two rooms by `MapLightDualBetween()` |
| Peeping (45) | as in play |
| Damage | `PlyrApproachCameraBetween()`, `DmgCamShotBetween()`: the flow the tick ran goes on by the share, never into the next flow or shot. A ghost that holds Rei goes with her (`hold_move`) |
| Layouts, messages | `B2dPartAhead()`: a part's own ease at the fractional frame; window alpha by `LayoutAnimBetween()` |
| Photo (33) | steps 7 to 10 and 14 by their counter less `p`; the others last a tick or stand still |
| Cutscenes (89) | `FodMoveBetween()` reads camera and lights at a fractional frame, as PAL's step of 1.2 has the ROM do; models are posed there; cloth and hair do the tick's step, then the share |

- **Cuts**: a cutscene's last frame before a cut stays until the tick that cuts, by the ROM's own list (`SceneCutTimingGet()`). Scene
  0070's list has 2237, inside a shot, for the cut after 2195: `FodMoveBetween()` corrects it. Whether the ROM has that too was not
  checked (no ELF in this checkout).
- **Order**: the damage camera looks at a ghost that moves only when drawn, after it. `EneShiftBetween()` has the ghost do its tick's
  step first (once: `ene_ticked`) and says how far it goes. Without it the camera stood still, or went half its way.

### What stays at 30 after stage 7

Night change (35), reload (36), menus, movies, the tattoo event's camera, a ghost's fading and its place in a mirror.

### Checks

- `replay.py record NAME --event scene:N --script tools/replay/scripts/scene.txt` plays a cutscene (N: row of scene.c's table).
  All 13 real-time ones were run to their end at 30 and 120: same state; no picture lies across a cut; the camera is on its way in
  all but 2 of the 28,815 pictures where it moves.
- `scripts/photo.txt` takes three photographs: same state at 60, 144 and 120. Steps 4 to 6, 8 to 10, 11 and 12 (hint picture, message, seal)
  came from a temporary build that forced them, same result.
- Recordings of doors, damage, death and peeping: by the motion log, camera and Rei are on their way but for cuts and turns.
- Recordings older than the blink fix (`j841`, `j226`, `j766`, `w3`, `j709`) differ from today's game at 30 already: compare two
  playbacks instead.
- **Ghost flag 0x100** (seen, not hidden) can differ for a few ticks between two runs at 30 too: it waits for the graphics card's answer.

## Stage 8, first part: pictures on time

At 144 and 240 pictures went out 3 to 5 ms late: a picture cost 4.9 ms in 618, 240 leaves 4.17, and the loop aimed at the
next time that had not passed, ready or not. So each showed where things had been earlier than it was seen.

- **Aim** (`ReiPan_BetweenNext()`): the first time that leaves room for the work, by a running estimate of a tick's part and a
  drawing's. At a multiple of the game's rate times are counted from the last tick, so ticks keep falling on pictures.
- **Rate** (`reipan_rate.cpp`, alone in `tools/replay/rate_test.cpp`): `picture_rate` is the most there may be. Where more than 10% of
  pictures (20% of those with a tick) would not fit, every second, third, ... is drawn; at a multiple of the game's rate only
  strides that divide a tick: 240, 120, 60, 30. One step down at a time; up again after 64 ticks that would fit, later if a rise did
  not last. Waiting for the display does not count as work. `--fast` playbacks do not use any of this.
- **Going back** cost 1.04 ms a picture. Asking Windows for the written pages is cheap (0.1 ms); asking with *reset* is not, because
  the next write to each page is then a fault, for 390 pages twice a picture. Now only the mark resets, and pages are copied only
  where they differ. In 618 the copying of a whole tick at 240 went from 5.8 ms to about 1.3 at 60 and 2.5 at 120 pictures.

| | Late, median / p95 before | now |
|---|---|---|
| 618 at 240 | 3.9 / 7.7 ms | 0.24 / 0.40 |
| 618 at 144 | 2.7 / 9.1 | 0.21 / 0.4 to 0.6 |

What runs with 240 asked for (640x448 window; `ch1` and `cam` from runs with some hitches, fewer in a bad spell): 240 for 76% of chapter 1, 120 for 79% of `cam`, 120 and 60 half each in 618, whose
fight takes 7 ms a picture. Before, 618 showed more pictures, about 5.6 a tick, but each at the wrong moment.

Checks: 13 recordings at 60 and 144 give the state of 30. Pictures of `cam`, `ch1`, `j217`, `j618` at 30 and 120 are as before, all
20,340 between ticks included, loading screens apart (made before the last change to the rate chooser, which playbacks do not use).

Traps in measuring:

- **Hitches of 40 to 200 ms are not the pacing's.** They come in spells, at any rate and with the setting off just the same. In a
  good spell 618 had none in 20 runs, 240 and off in turns. In a bad one, a tick's mean with it off / at 240: `cam` 38.2 / 34.2 ms,
  `ch1` 37.4 / 35.8, `pal` 43.9 / 41.8 (40 is right there); 618 off 38.9. It is the machine: other games stutter too, and a program
  that only sleeps 1 ms is held up by 92 ms as well. Something else of normal priority shares its core while most others idle.
  618 in turns, three runs each at normal / above normal priority (set from outside): a tick's mean 33.3 to 64.8 / 33.3 ms with the setting
  off, 38.1 to 86.7 / 33.4 at 240. The other load is `WmiPrvSE.exe` with `WmiPerfInst`: 60 to 110% of a core all day, for some 10
  performance counter queries a second, all from a laptop maker's monitoring tool: with that stopped they went to 0,
  the load went, the sleeper's late wakes from 80 to 100 in 10 s to 1 to 6, and 618 ran at 33.3 to 33.5 ms in six runs at normal priority.
  The tool starts again by itself, quiet at first; what sets it off is not known. Before timing runs look whether `WmiPrvSE.exe` is
  busy, or raise the game's priority.
- The first start of a new build waits for Windows' scan, up to five minutes, before the game begins.
- `period` is from start to start. A tick at V-blanks starts early and waits, one with a picture time starts late, so the first of
  play after a menu reads 58 ms; what is shown is 33 apart.

## Stage 8, second part: no interpolation left, cheaper drawing

- **Removed**: the extra presents, the blended camera and geometry with their pairing, reprojection, the sky layer, the anchors, the
  elastic tick; some 3,250 lines of `reipan_renderer.cpp`. `PresentFrame()` is the only present.
- **Options > Framerate**: Original (30), 60, Unlocked (the display's rate). In an old `reipan.ini`, `extra_presents` above 0 with no
  `picture_rate` or 0 is read as Unlocked.
- **Vertex lighting** (`MeshLighter`, `reipan_graph3d.cpp`): the kernels of `gra3dCalcVu1VertexColor()` in SSE, three lights at a time, in
  the same order of operations so that every bit is the same. Change one and you change the other.
- **Depth for the visibility questions** is drawn for the tick's own picture only, not again for a repeat.
- **Blur stashes** kept on capture slots are no longer read back from GS memory too (`LocalCopyLtoBAdrs()`): nothing read them, and
  each cost 280 KB of going back. The framebuffer case stays: `effect_oth.c` reads it.
- The overlay compares the settings every 50 ms, not every picture.
- **Tried, dropped**: skipping a texture upload that GS memory already holds. Only 13 to 16% of uploads (by count) are such (618, chapter 1), because
  rooms and characters share the same blocks and overwrite each other.

Asked for 240 (640x448 window, 240 Hz display). Drawing and present of a picture, median over ticks of the better of two runs; pictures
shown a tick (8 is all) over both runs. "Before" is the build with the first part of stage 8:

| | Picture before | now | Shown before | now |
|---|---|---|---|---|
| 618 | 5.04 ms | 4.05 | 2.96 | 4.19 |
| `cam` | 2.99 | 2.29 | 5.59 | 6.23 |
| chapter 1 | 1.65 | 1.46 | 7.20 | 7.75 |

The least time a tick took over several runs in turns is what to compare: one run against another differs by more than the gain. What
is left is spread thin: going back about a tenth, the graphics driver, the sprites, the meshes' own vertices.

Checks: 13 recordings, `s2`, `photo`, `j226`, `j709` and `w3` at 60 and 144 give the state of 30. Seven recordings at 120, 51,022
pictures against the build before: 177 differ, all on loading screens or in phase 0, as they do between two runs of one build.
Options > Framerate was not opened by hand; its three values were tried through `reipan.ini`.

Not done: following the display's own clock. Not checked: a screen with someone watching, VRR, larger windows.
