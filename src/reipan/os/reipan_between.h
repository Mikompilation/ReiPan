#ifndef REIPAN_BETWEEN_H
#define REIPAN_BETWEEN_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Pictures between the ticks: when they are due, and what the frame loop
 * (main.c, GameSystemPicture) and the drawing need to know about them.
 *
 * The rate is in pictures a second and 0 is off, which leaves the loop, its
 * waits and its presents exactly as they were.  Any rate goes; one that is not a
 * multiple of the tick rate makes some ticks draw twice (reipan_step.h).  It is
 * the most there may be: where a room is too much for it, every second or third
 * picture is drawn (reipan_rate.h).
 */
#define REIPAN_PICTURES_DISPLAY (-1)    /* as many as the display shows */

void ReiPan_BetweenSetRate(int rate);
int  ReiPan_BetweenGetRate(void);

/* The rate is set, and this build and this moment allow it. */
int ReiPan_BetweenOn(void);

/* The tick is about to draw: what a picture after it starts from. */
void ReiPan_BetweenMark(void);

/* This tick was marked. */
int ReiPan_BetweenMarked(void);

/* ---- the frame loop ------------------------------------------------------ */

/* Move on to the next picture, and say when it is due: the first time that leaves
 * room for the work, so that what it shows is where things are when it is seen.
 * `frame` is a tick's length. */
uint64_t ReiPan_BetweenNext(uint64_t frame);

/* The next picture has a whole tick in it (`whole`), a drawing after that or
 * without one (`between`), or both. */
void ReiPan_BetweenPlanned(int whole, int between);

/* A whole tick begins.  `paced`: it has a picture time, from
 * ReiPan_BetweenNext(), and waits for that instead of for V-blanks.  `shown` 0:
 * it is past already and the tick's own drawing is dropped. */
void ReiPan_BetweenBeginTick(int paced, int shown);
int  ReiPan_BetweenPaced(void);
void ReiPan_BetweenWait(void);

/* What waited has been presented. */
void ReiPan_BetweenShown(void);

/* A tick paced by V-blanks, `frame` long, has waited: count on from here. */
void ReiPan_BetweenFollow(uint64_t frame);

/* Around a picture between two ticks, its presentation included: what drawing
 * keeps on the graphics card for the next tick stays the tick's own. */
void ReiPan_BetweenBeginPicture(void);
void ReiPan_BetweenEndPicture(void);

#ifdef __cplusplus
}
#endif

#endif /* REIPAN_BETWEEN_H */
