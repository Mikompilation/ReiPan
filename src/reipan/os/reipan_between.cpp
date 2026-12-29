/* ==========================================================================
 *  reipan_between.cpp  (when the pictures between the ticks are due)
 * ======================================================================== */

#include "reipan_between.h"

#include "reipan_pacing.h"
#include "reipan_rate.h"
#include "reipan_rewind.h"
#include "reipan_step.h"
#include "reipan_time.h"

#include "../rendering/reipan_renderer.h"
#include "../replay/reipan_replay.h"

#include <algorithm>

namespace
{

int g_rate = 0;         /* as set */
int g_display_rate = 0;  /* the display's, when that is what is set */
bool g_marked = false;
bool g_paced = false;
bool g_shown = true;
bool g_repeat = false;

/* When the newest picture is due.  In a replay that waits for nothing this is
 * the only clock there is, so that its pictures do not depend on how fast the
 * machine happens to be. */
uint64_t g_due = 0;

/* The picture being made: since when, what is in it, and how long the display
 * had been waited for by then.  0: none that is timed. */
uint64_t g_begun = 0;
bool g_whole = false;
bool g_between = false;
uint64_t g_display_wait = 0;
uint64_t g_ready = 0;
uint64_t g_waited = 0;

/* How long before its time a picture has to be begun: a tick's part and the
 * drawing's (ReiPan_PacingEstimate). */
uint64_t g_tick_work = 0;
uint64_t g_picture_work = 0;

/* The pictures wanted a second. */
int WantedRate()
{
    if (g_rate != REIPAN_PICTURES_DISPLAY)
    {
        return g_rate;
    }
    const int rate =
        std::clamp((int)(ReiPan_RendererDisplayRefresh() + 0.5f), 30, 360);
    if (rate != g_display_rate)
    {
        g_display_rate = rate;
        ReiPan_RateForget();
    }
    return rate;
}

/* The picture is ready and now waits for its time. */
void NoteReady()
{
    if (g_begun != 0 && g_ready == 0)
    {
        g_ready = ReiPan_GetPerformanceCounter() - g_begun;
    }
}

/* It is on its way to the display. */
void NoteShown()
{
    if (g_begun == 0)
    {
        return;
    }
    /* A hitch is no workload. */
    const uint64_t most = ReiPan_GetPerformanceFrequency() / 50;
    const uint64_t ready = std::min(g_ready, most);
    if (!g_whole)
    {
        g_picture_work = ReiPan_PacingEstimate(g_picture_work, ready);
    }
    else
    {
        const uint64_t drawing = g_between ? g_picture_work : 0;
        g_tick_work = ReiPan_PacingEstimate(g_tick_work, ready - std::min(ready, drawing));
    }

    /* Waiting for the display is no work either. */
    const uint64_t since = ReiPan_GetPerformanceCounter() - g_waited;
    const uint64_t display = ReiPan_RendererDisplayWait() - g_display_wait;
    ReiPan_RateWorked((double)(g_ready + since - std::min(since, display)) /
                          (double)ReiPan_GetPerformanceFrequency(),
                      g_whole);
    g_begun = 0;
}

} // namespace

extern "C" {

void ReiPan_BetweenSetRate(int rate)
{
    rate = rate < 0 ? REIPAN_PICTURES_DISPLAY
                    : (rate == 0 ? 0 : std::clamp(rate, 30, 360));
    if (rate != g_rate)
    {
        g_rate = rate;
        ReiPan_RateForget();
    }
}

int ReiPan_BetweenGetRate(void)
{
    return g_rate;
}

int ReiPan_BetweenOn(void)
{
    return g_rate != 0 && ReiPan_GetVBlankWaitOverride() == 0 && ReiPan_RewindWorks();
}

void ReiPan_BetweenMark(void)
{
    if (ReiPan_StepIsPartial() || !ReiPan_BetweenOn())
    {
        return;
    }
    {
        ReiPan_TickTimeScope timed(REIPAN_TICK_REWIND);
        ReiPan_RewindMark();
    }
    ReiPan_ReplayMark();
    g_marked = true;
}

int ReiPan_BetweenMarked(void)
{
    return g_marked ? 1 : 0;
}

uint64_t ReiPan_BetweenNext(uint64_t frame)
{
    const uint64_t second = ReiPan_GetPerformanceFrequency();
    const uint64_t slot = second / (uint64_t)WantedRate();
    if (ReiPan_ReplayUnpaced() || frame == 0)
    {
        g_due += slot;
        return g_due;
    }

    /* At a rate that is a multiple of the game's the pictures are counted from
     * the last tick, so that the next one falls on a picture whatever was left
     * out in between. */
    const double slots = (double)frame / (double)slot;
    const int nearest = (int)(slots + 0.5);
    const int even = slots - nearest < 0.01 && nearest - slots < 0.01 ? nearest : 0;
    const uint64_t step = slot * (uint64_t)ReiPan_RateStride((double)slot / (double)second,
                                                             (int)(slots + 0.01), even);
    const uint64_t at = ReiPan_StepAt();
    const uint64_t from = even != 0 && at <= g_due ? at : g_due;
    uint64_t due = from + ((g_due - from) / step + 1) * step;

    /* Pictures that cannot be ready are left out.  The clock itself never waits
     * for them: the game keeps its speed on a machine that cannot draw as many
     * as were asked for. */
    const uint64_t now = ReiPan_GetPerformanceCounter();
    g_begun = now;
    for (;;)
    {
        /* The same sliver as in ReiPan_StepPlan(). */
        const uint64_t near_by = frame / 128;
        const uint64_t tick = at + frame;
        uint64_t work = g_picture_work;
        if (due + near_by >= tick)
        {
            work = g_tick_work + (due > tick + near_by ? g_picture_work : 0);
        }
        if (due >= now + work)
        {
            break;
        }
        due += step;
    }
    g_due = due;
    return g_due;
}

void ReiPan_BetweenPlanned(int whole, int between)
{
    g_whole = whole != 0;
    g_between = between != 0;
    g_ready = 0;
    g_display_wait = ReiPan_RendererDisplayWait();
}

void ReiPan_BetweenBeginTick(int paced, int shown)
{
    g_paced = paced != 0;
    g_shown = shown != 0;
    g_marked = false;
    ReiPan_RendererBeginTick(ReiPan_BetweenOn());
}

int ReiPan_BetweenPaced(void)
{
    return g_paced ? 1 : 0;
}

void ReiPan_BetweenWait(void)
{
    /* A tick that is not shown leaves the wait to the picture in its place. */
    if (g_shown && !ReiPan_ReplayUnpaced())
    {
        NoteReady();
        ReiPan_PacingWaitUntil(g_due);
        g_waited = ReiPan_GetPerformanceCounter();
        ReiPan_TickTimeDue(g_due);
    }
}

void ReiPan_BetweenFollow(uint64_t frame)
{
    g_due = ReiPan_ReplayUnpaced() ? g_due + frame : ReiPan_GetPerformanceCounter();
    g_begun = 0;
    ReiPan_StepPlan(g_due, frame, 0);
}

void ReiPan_BetweenShown(void)
{
    if (g_ready != 0)       /* a tick that is not shown has more to come */
    {
        NoteShown();
    }
}

void ReiPan_BetweenBeginPicture(void)
{
    g_repeat = g_shown;
    g_shown = true;     /* this one is */
    if (g_repeat)
    {
        ReiPan_RendererBeginRepeat();
    }
}

void ReiPan_BetweenEndPicture(void)
{
    if (g_repeat)
    {
        ReiPan_RendererEndRepeat();
    }
    ReiPan_PictureCheck(g_repeat);
}

} // extern "C"
