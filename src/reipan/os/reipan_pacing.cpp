/* ==========================================================================
 *  reipan_pacing.cpp  (host frame-pacing override)
 * ======================================================================== */

#include "reipan_pacing.h"

#include "reipan_time.h"

#include <algorithm>
#include <atomic>

/* Written from the UI thread's frame (inside the game loop, between ticks) and
 * read by vfunc() on the same thread, so no synchronisation is needed -- the
 * V-blank thread never looks at this. */
static int s_vblank_wait_override;

/* The field's length, written by the V-blank thread. */
static std::atomic<uint64_t> s_field_period;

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

int ReiPan_ResolveVBlankWait(int game_requested)
{
    if (s_vblank_wait_override > 0)
    {
        return s_vblank_wait_override;
    }

    /* vfunc()'s wait loop divides by nothing but does subtract, and a zero or
     * negative request would turn its `do { remain--; } while (remain != 0)`
     * into a very long wait.  The game never asks for one; a future caller
     * might. */
    return game_requested > 0 ? game_requested : 1;
}

void ReiPan_PacingSignalField(uint64_t period_ns)
{
    s_field_period = (uint64_t)((double)period_ns * 1.0e-9 *
                                (double)ReiPan_GetPerformanceFrequency());
}

uint64_t ReiPan_PacingFieldPeriod(void)
{
    return s_field_period;
}

uint64_t ReiPan_PacingEstimate(uint64_t estimate, uint64_t sample)
{
    const uint64_t most = ReiPan_GetPerformanceFrequency() / 2000;
    return sample > estimate
               ? estimate + std::min((sample - estimate + 3) / 4, most)
               : estimate - (estimate - sample) / 16;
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
