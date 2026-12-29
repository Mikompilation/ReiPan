/* ==========================================================================
 *  reipan_step.cpp  (whole ticks, and the parts of one between them)
 *
 *  Nothing here knows the game or reads a clock: the frame loop passes both in,
 *  and tools/replay/step_test.cpp drives this file on its own.
 * ======================================================================== */

#include "reipan_step.h"
#include "reipan_rand.h"

#include <cmath>

namespace
{

/* How near a whole tick a picture has to be to be taken for it, as a part of an
 * original frame: 0.26 ms in play.  The clock can be led by that much a frame,
 * so it is also how far the game's speed may follow a display that is not quite
 * at a multiple of its rate: under 1%.  In play the usual rates that fall between
 * ticks stay clear of it (144 Hz comes within 1/24, 165 Hz within 1/11). */
constexpr uint64_t kNear = 128;

/* The running step. */
float g_share = 1.0f;
float g_last_share = 0.0f;
bool g_partial = false;
unsigned long long g_dice = 0;      /* the random stream as a moving scope found it */
bool g_moving = false;
unsigned int g_frames = 0;

/* When the newest whole tick is due on screen. */
uint64_t g_at = 0;
bool g_at_known = false;

ReiPan_StepPicture Restart(uint64_t due)
{
    g_at = due;
    g_at_known = true;
    return {1, 0.0f};
}

float Part(uint64_t time, uint64_t frame)
{
    const float part = (float)((double)time / (double)frame);
    return part < 1.0f ? part : std::nextafter(1.0f, 0.0f);
}

} // namespace

extern "C" {

float ReiPan_StepShare(void)
{
    return g_share;
}

int ReiPan_StepIsPartial(void)
{
    return g_partial ? 1 : 0;
}

void ReiPan_StepMoveBegin(void)
{
    /* The drawing that follows has to throw the dice its tick threw, or every
     * flicker in the picture changes with it.  So the scope's own do not count. */
    if (g_partial && !g_moving)
    {
        g_dice = ReiPan_RandState();
    }
    g_moving = g_partial;
}

void ReiPan_StepMoveEnd(void)
{
    if (g_moving)
    {
        ReiPan_SRand(g_dice);
    }
    g_moving = false;
}

int ReiPan_StepMoving(void)
{
    return g_moving ? 1 : 0;
}

float ReiPan_StepMove(void)
{
    return g_moving ? g_share : 1.0f;
}

float ReiPan_StepDecay(float k)
{
    /* Not by way of pow(k, 1): a whole tick has to be the ROM's to the bit. */
    if (!g_moving)
    {
        return k;
    }
    if (g_share <= 0.0f)
    {
        return 1.0f;
    }
    /* Something that changes sign every frame has no path in between; go
     * straight. */
    if (k < 0.0f)
    {
        return 1.0f + (k - 1.0f) * g_share;
    }
    return std::pow(k, g_share);
}

float ReiPan_StepEase(float k)
{
    return g_moving ? 1.0f - ReiPan_StepDecay(1.0f - k) : k;
}

float ReiPan_StepOver(float n)
{
    if (!g_moving)
    {
        return n;
    }
    const float ease = ReiPan_StepEase(1.0f / n);
    return ease > 0.0f ? 1.0f / ease : INFINITY;
}

float ReiPan_StepFollow(float x, float was, float to, float k)
{
    if (!g_moving || k >= 1.0f || k <= 0.0f || g_share <= 0.0f)
    {
        return x + (to - x) * ReiPan_StepEase(k);
    }
    /* Behind something at a steady speed it ends up a steady way behind; only
     * what it is off from that wears away.  For a share of 1 this is the line
     * above. */
    const float behind = (to - was) / g_share * (1.0f - k) / k;
    return to - ((was - x - behind) * ReiPan_StepDecay(1.0f - k) + behind);
}

float ReiPan_StepCount(int count)
{
    return g_moving ? (float)count + g_share : (float)count;
}

float ReiPan_StepAhead(void)
{
    return g_partial ? g_share : 0.0f;
}

unsigned int ReiPan_StepFrames(void)
{
    return g_frames;
}

float ReiPan_StepLastShare(void)
{
    return g_last_share;
}

uint64_t ReiPan_StepAt(void)
{
    return g_at;
}

ReiPan_StepPicture ReiPan_StepPlan(uint64_t due, uint64_t frame, int fine)
{
    if (fine == 0 || !g_at_known || frame == 0)
    {
        return Restart(due);
    }

    const uint64_t near_by = frame / kNear;
    const uint64_t since = due > g_at ? due - g_at : 0;
    if (since + near_by < frame)
    {
        return {0, Part(since, frame)};
    }

    /* Early or late by next to nothing, or so late that a frame is lost. */
    if (since <= frame + near_by || since >= frame * 2)
    {
        return Restart(due);
    }
    g_at += frame;
    return {1, Part(since - frame, frame)};
}

void ReiPan_StepBeginWhole(void)
{
    g_moving = false;
    g_partial = false;
    g_share = 1.0f;
    g_frames++;
}

void ReiPan_StepBeginPartial(float share)
{
    g_partial = true;
    g_share = share > 0.0f ? (share < 1.0f ? share : std::nextafter(1.0f, 0.0f)) : 0.0f;
}

void ReiPan_StepEndPartial(void)
{
    g_last_share = g_share;
    g_moving = false;
    g_partial = false;
    g_share = 1.0f;
}

} // extern "C"
