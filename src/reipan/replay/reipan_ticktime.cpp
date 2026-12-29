/* ==========================================================================
 *  reipan_ticktime.cpp  (logic against drawing -- reipan_replay.h)
 *
 *  Drawing the game more often than its logic runs costs one more drawing a
 *  picture, so what matters is how a tick divides.  `logic` and `draw` are
 *  IngameMain and IngameDrawSub; `present` is the renderer's end of the frame;
 *  `other` is the rest of the tick outside the V-blank wait: the phase engine,
 *  the pad, the sound commands and the menus.  Game thread time, not the GPU's.
 *
 *  `period` is from the last tick's start to this one's, `late` how far past its
 *  time the latest of the pictures since then went out (reipan_between.h), and
 *  `shown` how many of them there were.
 * ======================================================================== */

#include "reipan_replay.h"

#include "../os/reipan_time.h"
#include "../../ingame/plyr/player.h"           /* GetPlyrAreaNo */
#include "../../ingame/ingame_wrk.h"
#include "../../main/gphase.h"

#include <SDL3/SDL.h>

#include <cstdio>

namespace
{

FILE *g_file = nullptr;
bool g_opened = false;
uint64_t g_begin = 0;
uint64_t g_period = 0;
uint64_t g_late = 0;
int g_shown = 0;
uint64_t g_spent[REIPAN_TICK_PARTS];

double Ms(uint64_t ticks)
{
    return (double)ticks * 1000.0 / (double)ReiPan_GetPerformanceFrequency();
}

} // namespace

extern "C" {

uint64_t ReiPan_TickTimeNow(void)
{
    return g_file != nullptr ? ReiPan_GetPerformanceCounter() : 0;
}

void ReiPan_TickTimeAdd(int part, uint64_t since)
{
    if (since != 0)
    {
        g_spent[part] += ReiPan_GetPerformanceCounter() - since;
    }
}

void ReiPan_TickTimeDue(uint64_t due)
{
    if (g_file != nullptr)
    {
        const uint64_t now = ReiPan_GetPerformanceCounter();
        g_late = SDL_max(g_late, now > due ? now - due : 0);
        g_shown++;
    }
}

void ReiPan_TickTimeBegin(void)
{
    if (!g_opened)
    {
        g_opened = true;
        const char *path = SDL_getenv("REIPAN_TICK_TIMES");
        if (path != nullptr && path[0] != '\0')
        {
            g_file = static_cast<FILE *>(ReiPan_ReplayOpenFile(path, "wb"));
            if (g_file == nullptr)
            {
                SDL_Log("ReiPan replay: cannot write the timings %s", path);
            }
            else
            {
                std::fputs("tick\tphase\tarea\tlogic\tdraw\tpresent\tother\twait\tbetween\trewind\tperiod\tlate\tshown\n", g_file);
            }
        }
    }
    for (int part = 0; part < REIPAN_TICK_BETWEEN; part++)
    {
        g_spent[part] = 0;
    }
    const uint64_t begin = ReiPan_TickTimeNow();
    g_period = g_begin != 0 ? begin - g_begin : 0;
    g_begin = begin;
}

void ReiPan_TickTimeEnd(unsigned int tick)
{
    if (g_file == nullptr || g_begin == 0)
    {
        return;
    }
    uint64_t rest = ReiPan_GetPerformanceCounter() - g_begin;
    for (int part = 0; part < REIPAN_TICK_BETWEEN; part++)
    {
        rest -= SDL_min(rest, g_spent[part]);
    }

    const GPHASE_NODE *leaf = GetGPhaseCtrl()->leaf;
    std::fprintf(g_file, "%u\t%d\t%d\t%.4f\t%.4f\t%.4f\t%.4f\t%.4f\t%.4f\t%.4f\t%.4f\t%.4f\t%d\n", tick,
                 leaf != nullptr ? leaf->id : -1,
                 ingame_wrk.plyr_wrk != nullptr ? GetPlyrAreaNo() : -1,
                 Ms(g_spent[REIPAN_TICK_LOGIC]), Ms(g_spent[REIPAN_TICK_DRAW]),
                 Ms(g_spent[REIPAN_TICK_PRESENT]), Ms(rest),
                 Ms(g_spent[REIPAN_TICK_WAIT]), Ms(g_spent[REIPAN_TICK_BETWEEN]),
                 Ms(g_spent[REIPAN_TICK_REWIND]), Ms(g_period), Ms(g_late), g_shown);
    g_late = 0;
    g_shown = 0;
    g_spent[REIPAN_TICK_BETWEEN] = 0;
    g_spent[REIPAN_TICK_REWIND] = 0;
}

} // extern "C"
