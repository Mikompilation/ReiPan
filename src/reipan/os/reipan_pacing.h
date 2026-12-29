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

/* The host's field clock: called from the V-blank thread, once per field. */
void ReiPan_PacingSignalField(uint64_t period_ns);

/* How long a field is, in performance-counter units; 0 before the first. */
uint64_t ReiPan_PacingFieldPeriod(void);

/* One step of an estimate of how long a piece of work takes.  It leans to the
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
