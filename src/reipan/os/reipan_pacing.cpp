/* ==========================================================================
 *  reipan_pacing.cpp  (host frame-pacing override)
 * ======================================================================== */

#include "reipan_pacing.h"

#include "reipan_thread.h"
#include "reipan_time.h"

#include <algorithm>
#include <mutex>

/* Written from the UI thread's frame (inside the game loop, between ticks) and
 * read by vfunc() on the same thread, so no synchronisation is needed -- the
 * V-blank thread never looks at this. */
static int s_vblank_wait_override;
static int s_last_resolved_wait;

/*
 * Constructed at static-init time, long before sceGsSyncVCallback() starts the
 * V-blank thread, so the signaller and the waiter never race to create it.
 */
static ReiPan_Sema *const s_field_sema = ReiPan_SemaCreate(0);

/* The field clock, written by the V-blank thread. */
static std::mutex s_field_lock;
static uint64_t   s_field_count;
static uint64_t   s_field_time;     // performance counter at the last field
static uint64_t   s_field_period;   // in performance-counter units

/* The elastic tick.  Game thread only, like the override above. */
static bool     s_elastic;
static bool     s_tick_valid;
static uint64_t s_tick_field;       // the field this tick was due to start on
static uint64_t s_tick_deadline;
static uint64_t s_tick_length;
static uint64_t s_presents_done;    // 0 once the game's share has been measured
static uint64_t s_game_work;

static uint64_t FieldCount()
{
    std::lock_guard<std::mutex> guard(s_field_lock);
    return s_field_count;
}

extern "C" {

void ReiPan_SetVBlankWaitOverride(int fields)
{
    if (fields <= 0)
    {
        s_vblank_wait_override = 0;
        return;
    }

    /* Eight fields is 7.5 fps; past that the loop stops being a measurement
     * and starts being a hang that looks like one. */
    s_vblank_wait_override = fields > 8 ? 8 : fields;
}

int ReiPan_GetVBlankWaitOverride(void)
{
    return s_vblank_wait_override;
}

int ReiPan_PacingLastVBlankWait(void)
{
    return s_last_resolved_wait;
}

int ReiPan_ResolveVBlankWait(int game_requested)
{
    if (s_vblank_wait_override > 0)
    {
        s_last_resolved_wait = s_vblank_wait_override;
        return s_vblank_wait_override;
    }

    /* vfunc()'s wait loop divides by nothing but does subtract, and a zero or
     * negative request would turn its `do { remain--; } while (remain != 0)`
     * into a very long wait.  The game never asks for one; a future caller
     * might. */
    s_last_resolved_wait = game_requested > 0 ? game_requested : 1;
    return s_last_resolved_wait;
}

void ReiPan_PacingSignalField(uint64_t period_ns)
{
    if (s_field_sema == 0)
    {
        return;
    }

    {
        std::lock_guard<std::mutex> guard(s_field_lock);
        s_field_count++;
        s_field_time   = ReiPan_GetPerformanceCounter();
        s_field_period = (uint64_t)((double)period_ns * 1.0e-9 *
                                    (double)ReiPan_GetPerformanceFrequency());
    }
    ReiPan_SemaSignal(s_field_sema);
}

void ReiPan_PacingSetElastic(int enable)
{
    s_elastic = enable != 0;
}

uint64_t ReiPan_PacingEstimate(uint64_t estimate, uint64_t sample)
{
    const uint64_t most = ReiPan_GetPerformanceFrequency() / 2000;
    return sample > estimate
               ? estimate + std::min((sample - estimate + 3) / 4, most)
               : estimate - (estimate - sample) / 16;
}

int ReiPan_PacingWaitTick(int fields)
{
    const uint64_t now  = ReiPan_GetPerformanceCounter();
    const uint64_t seen = FieldCount();

    if (!s_elastic || s_field_sema == 0 || seen == 0)
    {
        s_tick_valid    = false;
        s_presents_done = 0;
        return 0;
    }

    if (s_presents_done != 0)
    {
        /* Capped at the tick: a load is not a workload, and an estimate of
         * seconds would take as long again to come back down. */
        s_game_work = ReiPan_PacingEstimate(
            s_game_work, std::min(now - s_presents_done, s_tick_length));
        s_presents_done = 0;
    }

    uint64_t due = s_tick_valid ? s_tick_field + (uint64_t)fields : seen + 1;
    if (seen > due + 1)
    {
        due = seen;
    }

    /* The backlog only wakes the loop below for nothing; the count decides. */
    while (ReiPan_SemaTryWait(s_field_sema))
    {
    }
    while (FieldCount() < due)
    {
        ReiPan_SemaWait(s_field_sema);
    }

    std::lock_guard<std::mutex> guard(s_field_lock);
    s_tick_valid    = true;
    s_tick_field    = due;
    s_tick_length   = (uint64_t)fields * s_field_period;
    s_tick_deadline = s_field_time - (s_field_count - due) * s_field_period +
                      s_tick_length;
    return 1;
}

int ReiPan_PacingGetTick(uint64_t *deadline, uint64_t *length)
{
    if (!s_elastic || !s_tick_valid)
    {
        return 0;
    }
    *deadline = s_tick_deadline;
    *length   = s_tick_length;
    return 1;
}

void ReiPan_PacingMarkPresentsDone(void)
{
    s_presents_done = ReiPan_GetPerformanceCounter();
}

uint64_t ReiPan_PacingGameWorkEstimate(void)
{
    return s_game_work;
}

void ReiPan_PacingWaitUntil(uint64_t counter)
{
    const uint64_t frequency = ReiPan_GetPerformanceFrequency();
    const uint64_t spin      = frequency / 5000;    // the last 0.2 ms

    for (;;)
    {
        const uint64_t now = ReiPan_GetPerformanceCounter();
        if (now >= counter)
        {
            return;
        }
        if (counter - now > spin)
        {
            ReiPan_SleepNs((uint64_t)((double)(counter - now - spin) * 1.0e9 /
                                      (double)frequency));
        }
    }
}

}
