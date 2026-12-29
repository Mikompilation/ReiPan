/*
 * Drives reipan_rate.cpp without the game.
 *
 *   cd tools/replay
 *   g++ -std=c++20 -O2 -Wall -Wextra -o ../../build/rate_test rate_test.cpp ../../src/reipan/os/reipan_rate.cpp
 *   ../../build/rate_test
 */

#include "../../src/reipan/os/reipan_rate.h"

#include <cstdio>
#include <random>

static int g_failed;
#define CHECK(c) do { if (!(c)) { g_failed++; std::printf("FAILED line %d  %s\n", __LINE__, #c); } } while (0)

static std::mt19937 g_dice(1);
static int g_changes;
static int g_stride;

/* Seconds of play at `hz`: milliseconds a picture, one with a tick, and by how
 * much either varies.  The stride at the end. */
static int Play(double hz, double between, double whole, double spread, double seconds)
{
    const double slots = hz / 30.0;
    const int nearest = (int)(slots + 0.5);
    const int even = slots - nearest < 0.01 && nearest - slots < 0.01 ? nearest : 0;
    std::uniform_real_distribution<double> off(1.0 - spread, 1.0 + spread);
    g_changes = 0;
    for (double time = 0, tick = 0; time < seconds; time += g_stride / hz)
    {
        const bool has_tick = time >= tick;
        tick += has_tick ? 1 / 30.0 : 0;
        ReiPan_RateWorked((has_tick ? whole : between) * off(g_dice) / 1000.0, has_tick);
        const int stride = ReiPan_RateStride(1.0 / hz, (int)(slots + 0.01), even);
        CHECK(stride >= 1 && stride <= (int)(slots + 0.01));
        CHECK(even == 0 || even % stride == 0);
        g_changes += stride != g_stride;
        g_stride = stride;
    }
    return g_stride;
}

static void Begin()
{
    ReiPan_RateForget();
    g_stride = 1;
}

int main()
{
    Begin();
    CHECK(Play(240, 2.5, 3.0, 0.2, 10) == 1 && g_changes == 0);     /* a light room: all */
    CHECK(Play(240, 4.6, 5.0, 0.2, 10) == 2 && g_changes == 1);     /* this fits 120     */
    CHECK(Play(240, 10, 11, 0.2, 10) == 4);                         /* 60, and not 80    */
    CHECK(Play(240, 2.5, 3.0, 0.2, 20) == 1);                       /* light again       */
    CHECK(Play(240, 60, 60, 0.2, 10) == 8);                         /* hopeless: 30      */

    CHECK(Play(240, 2.5, 3.0, 0.2, 40) == 1);                       /* and back from it  */
    Begin();
    CHECK(Play(60, 40, 40, 0.2, 3) == 2);                           /* a load            */
    CHECK(Play(60, 5, 6, 0.2, 5) == 1);

    Begin();
    CHECK(Play(144, 3, 6, 0.1, 10) == 1 && g_changes == 0);
    CHECK(Play(144, 5, 9, 0.1, 10) == 2);                           /* the tick's two    */
    CHECK(Play(60, 5, 9, 0.1, 10) == 1);
    CHECK(Play(45, 5, 9, 0.1, 10) == 1);

    /* On the edge it settles, and tries less and less often. */
    Begin();
    Play(240, 3.9, 4.0, 0.25, 60);
    CHECK(g_changes <= 12);
    /* One hitch is no reason. */
    Begin();
    Play(240, 2.5, 3.0, 0.1, 5);
    ReiPan_RateWorked(0.2, 0);
    CHECK(Play(240, 2.5, 3.0, 0.1, 5) == 1 && g_changes == 0);

    std::puts(g_failed == 0 ? "all checks passed" : "failed");
    return g_failed != 0;
}
