#ifndef REIPAN_PACING_H
#define REIPAN_PACING_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Host override for the game loop's per-frame V-blank wait.
 *
 * The game paces itself in vfunc() by waiting SYSTEM_VBLANK_WAIT_NUM CRTC
 * fields per logical frame -- 2, so 30 fps against a 60 Hz field rate.  That
 * value is the game's, not the port's: movie.c drops it to 1 for the duration
 * of a PSS movie and puts it back afterwards, so it cannot simply be edited.
 *
 * This is a *measurement harness*, not a setting, and it is deliberately not
 * persisted to reipan.ini.  One field per frame runs the whole game at double
 * speed, because every timer, animation step and movement integration in the
 * engine is a fixed per-frame increment with no delta time -- the point is not
 * that it is playable, it is that the profiler's workload figures are then
 * taken at the frame rate you are asking about instead of inferred from a
 * 30 Hz sample.
 *
 * Read the answer off the profiler overlay: `vblank_deadline_misses` rising at
 * one field per frame means the workload does not fit in 16.7 ms, and the
 * per-phase breakdown says what to do about it.
 */

/* Fields to wait per frame, or 0 to follow whatever the game asked for.
 * Values are clamped to 1..8. */
void ReiPan_SetVBlankWaitOverride(int fields);

/* The current override, or 0 when the game is in charge. */
int ReiPan_GetVBlankWaitOverride(void);

/* What vfunc() should actually wait for: the override when one is set,
 * otherwise the value the game requested. */
int ReiPan_ResolveVBlankWait(int game_requested);

/* The field count vfunc() last resolved, or 0 before the first frame. */
int ReiPan_PacingLastVBlankWait(void);

/*
 * The elastic tick: how the game is paced while frame smoothing is on.
 *
 * vfunc()'s own wait is all or nothing.  It ends with an unconditional
 * WaitSema(), so a tick that needs a hair over its two fields is held for a
 * third.  With one present a tick there are 33 ms before that bites; with an
 * in-between shown halfway, the rest of the tick has to fit in the one field
 * left after it, and a scene that costs 17 ms falls straight to two presents
 * every three fields -- 40 frames a second, and the game at two thirds speed,
 * on a machine that is idle half the time.
 *
 * So while smoothing is on the tick waits for an absolute field instead: the
 * previous tick's plus the count the game asked for.  A tick that finishes
 * late starts the next one at once and the time is made up there.  Only up to
 * one field of lateness is carried; past that (a load, a real overload) the
 * debt is dropped, so the game never runs fast to catch up on a long stall.
 *
 * With smoothing off ReiPan_PacingWaitTick() returns 0 and vfunc() does the
 * ROM's wait, unchanged.
 */

/* Called from the V-blank thread, once per field. */
void ReiPan_PacingSignalField(uint64_t period_ns);

void ReiPan_PacingSetElastic(int enable);

/* Wait out the tick.  Returns 0, having waited for nothing, when the elastic
 * tick is off or no field has been signalled yet. */
int ReiPan_PacingWaitTick(int fields);

/* The tick being played, in performance-counter units: when it is due to end
 * and how long it is.  Returns 0 when the elastic tick is not running. */
int ReiPan_PacingGetTick(uint64_t *deadline, uint64_t *length);

/* The game's own share of a tick: from the last present of one to its wait for
 * the next.  The renderer marks the start. */
void ReiPan_PacingMarkPresentsDone(void);
uint64_t ReiPan_PacingGameWorkEstimate(void);

/* One step of that estimate, for the renderer's own costs too.  It leans to the
 * slow side: up a quarter of the way at a time, down a sixteenth.  Never up by
 * more than half a millisecond, so a single hitch is not taken for the
 * workload. */
uint64_t ReiPan_PacingEstimate(uint64_t estimate, uint64_t sample);

/* Block until the performance counter reaches `counter`. */
void ReiPan_PacingWaitUntil(uint64_t counter);

#ifdef __cplusplus
}
#endif

#endif /* REIPAN_PACING_H */
