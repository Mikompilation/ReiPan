#ifndef REIPAN_STEP_H
#define REIPAN_STEP_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Pictures between the game's ticks, with nothing blended (native-fps.md).
 *
 * An *original frame* is a tick as the ROM paced it: SYSTEM_VBLANK_WAIT_NUM
 * fields, 1/30 s in play and 1/25 s in PAL.  Only a *whole tick*, the ROM's own,
 * changes the game for good.  A picture due a part `p` of an original frame
 * after the last one comes from a *partial step*: the game's movement code run
 * by `p` from what the whole tick left, drawn, and thrown away.
 *
 * MioPan's miopan_step.h is the model for the helpers, but there every small
 * step is kept.  Here none is, so nothing adds up and `p` can be any number.
 */

/* ---- for game code ------------------------------------------------------ */

/* The part of an original frame the running step covers: 1 in a whole tick,
 * 0 <= p < 1 in a partial step.
 *     pos += v            pos += v * ReiPan_StepShare() */
float ReiPan_StepShare(void);

/* Nonzero in a partial step.  Counters, scripts, random numbers, sounds, loads
 * and rumble do not run there. */
int   ReiPan_StepIsPartial(void);

/*
 * What has been given a movement of its own runs between ReiPan_StepMoveBegin()
 * and End(), before the picture is drawn; there the helpers below go by the
 * share.  Everywhere else, the drawing of a partial step included, they give what
 * they give in a whole tick: the drawing starts from before the tick's own and
 * has to do all of its steps again.
 */
void  ReiPan_StepMoveBegin(void);
void  ReiPan_StepMoveEnd(void);
int   ReiPan_StepMoving(void);

/* The part of an original frame to move by: the share while moving, else 1. */
float ReiPan_StepMove(void);

/* For a movement written once a frame:
 *     x += (to - x) * k   x += (to - x) * ReiPan_StepEase(k)   (/ n: k = 1.0f / n)
 *     v *= k              v *= ReiPan_StepDecay(k)
 * Both give back k itself, to the bit, in a whole tick, and change nothing at
 * p = 0. */
float ReiPan_StepEase(float k);
float ReiPan_StepDecay(float k);

/* The same for x += (to - x) / n where n is no constant: what to divide by. */
float ReiPan_StepOver(float n);

/* x += (to - x) * k once a frame, after something that is itself on the move:
 * `was` is what it followed in the last frame.  Easing towards where that is now
 * would fall behind and catch up in every frame. */
float ReiPan_StepFollow(float x, float was, float to, float k);

/* A frame counter as drawing should read it: `count` in a whole tick, count + p
 * in a partial step. */
float ReiPan_StepCount(int count);

/* How far a picture is ahead of the whole tick it is drawn from: p in a partial
 * step, 0 in a whole tick, inside the moving scope or not.  For what moves by
 * being drawn: the drawing of a partial step does the tick's own step again, and
 * then shows its counter, `cnt + ReiPan_StepAhead()`, this much further on. */
float ReiPan_StepAhead(void);

/* Whole ticks begun so far: what to measure time with where the game used
 * sys_wrk.count, which picks the frame buffer and so goes by the picture. */
unsigned int ReiPan_StepFrames(void);

/* ---- for the frame loop, on the game thread ------------------------------ */

/* What the next picture needs. */
struct ReiPan_StepPicture
{
    int   whole;    /* run a whole tick first                                */
    float share;    /* then a partial step of this much; 0: none, draw the   */
                    /* whole tick itself (or, with whole 0, show it again)   */
};

/*
 * Plan the picture that will be shown at `due`, for an original frame of
 * `frame`, both in performance-counter units.  With `fine` 0 it is a whole tick
 * and nothing else, whenever it comes, and time is counted on from it.
 *
 * There is never more than one whole tick to a picture: a game that cannot keep
 * up slows down, as it always did, and owes nothing afterwards.  A picture that
 * all but meets a whole tick is taken to meet it, and the clock moves over to
 * it; otherwise a display at 59.94 Hz would need a second drawing for a sliver.
 */
struct ReiPan_StepPicture ReiPan_StepPlan(uint64_t due, uint64_t frame, int fine);

/* When the newest whole tick was due. */
uint64_t ReiPan_StepAt(void);

/* The share of the newest partial step, once it is over. */
float ReiPan_StepLastShare(void);

/* Around the two kinds of step. */
void ReiPan_StepBeginWhole(void);
void ReiPan_StepBeginPartial(float share);
void ReiPan_StepEndPartial(void);

#ifdef __cplusplus
}
#endif

#endif /* REIPAN_STEP_H */
