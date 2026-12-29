/* ==========================================================================
 *  reipan/replay/reipan_replay.h  (record a run, play it back, compare)
 *
 *  A test tool for changes to the game's timing (native-fps.md, stage 0).
 *  Nothing here does anything unless its environment variable is set:
 *
 *      REIPAN_RECORD=<file>          write down what reaches the game from outside
 *      REIPAN_REPLAY=<file>          feed a recording back instead
 *      REIPAN_STATE_LOG=<file>       one row of game state a tick, tab separated
 *      REIPAN_TICK_TIMES=<file>      one row of timings a tick, tab separated
 *      REIPAN_PICTURE_CHECK=<file>   one row for each picture between two ticks
 *      REIPAN_REPLAY_FAST=1          do not wait for V-blanks
 *      REIPAN_RECORD_SCRIPT=<file>   press the pad from a script (tools/replay/)
 *      REIPAN_RECORD_TICKS=<n>       stop after n ticks of normal play
 *
 *  tools/replay/replay.py sets them; use that.
 *
 *  Only what comes from outside the simulation is recorded: the pad, the
 *  mouse and gyro, the port's menus, the sound processor's status, when movies
 *  are ready and over, the renderer's occlusion answers, the clock and the
 *  random seed.  Everything else has to come out the same by itself, and the
 *  state log shows whether it did.  What starts the game somewhere
 *  (REIPAN_WARP and the like) is kept in the recording.
 *
 *  Not recorded: the pointer in menus (it is off meanwhile), the Debug
 *  windows, and settings changed during the run.
 * ======================================================================== */
#ifndef REIPAN_REPLAY_H
#define REIPAN_REPLAY_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* What a recorded value is.  Part of the file format: add at the end. */
enum
{
    REIPAN_REPLAY_PAD = 1,          /* scePadRead's 32-byte report           */
    REIPAN_REPLAY_MOUSE_BUTTONS,    /* pad bits and film step of the mouse   */
    REIPAN_REPLAY_MOUSE_LOOK,       /* float yaw, pitch                      */
    REIPAN_REPLAY_GYRO_LOOK,        /* float yaw, pitch                      */
    REIPAN_REPLAY_UI,               /* an answer of the RmlUi menus          */
    REIPAN_REPLAY_IOP,              /* IOP_RET_STATUS                        */
    REIPAN_REPLAY_MOVIE,            /* playPssMain / SetTexPacket's result   */
    REIPAN_REPLAY_MOVIE_READY,      /* playPssIsReady                        */
    REIPAN_REPLAY_DEPTH,            /* an occlusion probe's answer           */
    REIPAN_REPLAY_RTC,              /* sceCdCLOCK                            */
    REIPAN_REPLAY_TITLE_ROOM,       /* the title backdrop's seed and clock   */
    REIPAN_REPLAY_SEED,             /* srand's argument at boot              */
};

/* Before anything of the game runs. */
void ReiPan_ReplayStart(void);

int ReiPan_ReplayActive(void);      /* recording or replaying */
int ReiPan_ReplayPlaying(void);     /* replaying              */
int ReiPan_ReplayUnpaced(void);     /* V-blanks are not to be waited for */

/*
 * Pass a value from outside through the recording.  Recording, it is written
 * down; replaying, it is overwritten with the recorded one; otherwise nothing
 * happens.  Game thread only.  The k-th value of a channel in a tick answers
 * the k-th request for it.
 */
void ReiPan_ReplayValue(int channel, void *value, int size);

/* The tick is about to draw (reipan_between.h).  A picture after it asks again
 * for what the drawing asked for, and in a playback gets the same answers; in a
 * recording its questions are left out. */
void ReiPan_ReplayMark(void);

/* A picture after the tick begins to ask. */
void ReiPan_ReplayAgain(void);

/* The same for a look, a float yaw and pitch.  A partial step's is not part of
 * the run: it is not recorded, and a playback has none to give. */
void ReiPan_ReplayLook(int channel, float look[2]);

/* getenv(), for the variables that say where the game starts: a playback gets
 * the recorded run's. */
const char *ReiPan_ReplayEnv(const char *name);

/* Around one GameSystemFrame(). */
void ReiPan_ReplayBeginTick(void);
void ReiPan_ReplayEndTick(void);

/* The recording script's buttons, over a 32-byte pad report. */
void ReiPan_ReplayScriptPad(unsigned char *rdata);

/*
 * The file loader's gate.
 *
 * The loader is a thread of its own and fires its callbacks -- game code --
 * whenever a file happens to be in.  While a recording or a playback runs it
 * is held at the gate during a tick and let through between ticks until its
 * queue is empty (FileLoadReplayBarrier), so a file asked for in tick N is
 * always in at tick N + 1.
 */
void ReiPan_ReplayLoaderEnter(void);    /* loader: about to serve a request   */
void ReiPan_ReplayLoaderLeave(void);    /* loader: served, callbacks included */
void ReiPan_ReplayGateOpen(void);
int  ReiPan_ReplayGateClose(void);      /* 0, still open: the loader is busy  */

/* fopen() for a UTF-8 path, as a FILE *; the C runtime's own is not on
 * Windows. */
void *ReiPan_ReplayOpenFile(const char *path, const char *mode);

/* reipan_statelog.cpp: one row for the tick that just ended. */
void ReiPan_StateLogTick(unsigned int tick);

/* reipan_picturecheck.cpp: a picture was shown, the tick's own or another. */
void ReiPan_PictureCheck(int between);

/* reipan_motionlog.cpp: one row for a picture of play that was just drawn. */
void ReiPan_MotionLog(void);

/* reipan_ticktime.cpp: how long the parts of a tick take on the game thread. */
enum
{
    REIPAN_TICK_LOGIC,      /* IngameMain                                     */
    REIPAN_TICK_DRAW,       /* IngameDrawSub                                  */
    REIPAN_TICK_WAIT,       /* WaitVBlank                                     */
    REIPAN_TICK_PRESENT,    /* the renderer's end of frame                    */
    REIPAN_TICK_BETWEEN,    /* the pictures between the last tick and this,   */
                            /* without the wait for their time                */
    REIPAN_TICK_REWIND,     /* of that, and of this tick: copying the game's  */
                            /* memory (reipan_rewind.h)                       */
    REIPAN_TICK_PARTS
};
void     ReiPan_TickTimeBegin(void);
void     ReiPan_TickTimeEnd(unsigned int tick);
uint64_t ReiPan_TickTimeNow(void);      /* 0 when nothing is being timed */
void     ReiPan_TickTimeAdd(int part, uint64_t since);
void     ReiPan_TickTimeDue(uint64_t due);      /* a picture due then goes out now */

#ifdef __cplusplus
}

/* Times the block it is declared in. */
struct ReiPan_TickTimeScope
{
    explicit ReiPan_TickTimeScope(int part) : part(part), since(ReiPan_TickTimeNow()) {}
    ~ReiPan_TickTimeScope() { ReiPan_TickTimeAdd(part, since); }
    ReiPan_TickTimeScope(const ReiPan_TickTimeScope &) = delete;
    ReiPan_TickTimeScope &operator=(const ReiPan_TickTimeScope &) = delete;

    int      part;
    uint64_t since;
};
#endif

#endif /* REIPAN_REPLAY_H */
