#ifndef REIPAN_REWIND_H
#define REIPAN_REWIND_H

#include <stddef.h>
#include <stdint.h>

/*
 * Going back to a moment of the current tick, and returning (native-fps.md,
 * stage 3).
 *
 * The ROM's drawing advances what it draws, so a picture between two ticks
 * cannot simply run it again.  Instead all of the game's memory is taken back to
 * where the tick's drawing began, the picture is made, and then everything is
 * set to how the tick left it.  Nothing done for that picture can reach the
 * game: not a counter, a random number, a request for a sound or an allocation.
 *
 * "All of the game's memory" is, without a list to keep:
 *   - the emulated EE RAM and the heap behind the game's `new`, which come from
 *     ReiPan_RewindAlloc(); the system says which pages were written;
 *   - the game's static variables, which the linker puts between those of
 *     reipan_rewind_first.cpp and reipan_rewind_last.cpp (CMakeLists.txt);
 *   - the few variables of the port named with ReiPan_RewindAdd().
 *
 * Not covered: the platform layer (src/sdk, src/reipan), the sound threads, the
 * GS memory and the graphics card.  What reaches those from a picture in between
 * asks ReiPan_StepIsPartial().
 */

#ifdef __cplusplus
extern "C" {
#endif

/* Zeroed memory that is part of the game's state, for the whole run.  Before
 * the first mark. */
void *ReiPan_RewindAlloc(size_t size);

/* A variable of the port that is part of it too. */
int ReiPan_RewindAdd(void *data, size_t size);

/* Whether this build and system can do it. */
int ReiPan_RewindWorks(void);

/* Remember now.  One moment is kept, the newest. */
void ReiPan_RewindMark(void);

/* Back to the mark, and return.  What another thread wants to write into the
 * game's memory waits in between.  The mark stays good for the next time. */
void ReiPan_RewindEnter(void);
void ReiPan_RewindLeave(void);

/* For such a thread, around the writing.  May be nested. */
void ReiPan_RewindLock(void);
void ReiPan_RewindUnlock(void);

/* Bytes copied by the last mark, and the last way back and return. */
void ReiPan_RewindCopied(size_t *mark, size_t *view);

/* The game's `new` (pc_prefix.h), zeroed. */
void *ReiPan_RewindNew(size_t size);

#ifdef __cplusplus
}
#endif

#endif /* REIPAN_REWIND_H */
