/*
 * Drives reipan_step.cpp without the game.
 *
 *   cd tools/replay
 *   g++ -std=c++20 -O2 -Wall -Wextra -o ../../build/step_test step_test.cpp ../../src/reipan/os/reipan_step.cpp
 *   ../../build/step_test
 */

#include "../../src/reipan/os/reipan_step.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>

static int g_failed;

/* The random stream (reipan_rand.cpp), which a moving scope puts back. */
static unsigned long long g_dice = 1;
extern "C" unsigned long long ReiPan_RandState(void) { return g_dice; }
extern "C" void ReiPan_SRand(unsigned long long seed) { g_dice = seed; }

#define CHECK(condition)                                                       \
    do                                                                         \
    {                                                                          \
        if (!(condition) && g_failed++ < 20)                                   \
        {                                                                      \
            std::printf("FAILED line %d  %s\n", __LINE__, #condition);         \
        }                                                                      \
    } while (0)

static const double kSecond = 1.0e7;        /* a counter of 10 MHz, as Windows has */
static const uint64_t kNtsc = 333333;
static const uint64_t kPal = 400000;

static uint64_t g_now = 1000000;

/* Shows pictures at `hz`, each off by up to `jitter` of one, and follows a
 * thing that moves 1 a frame.  Reports what the run looked like. */
struct Run
{
    int pictures = 0, whole = 0, twice = 0;
    double seconds = 0, moved = 0, worst = 0;
};

static Run Show(double hz, uint64_t frame, int count, double jitter = 0, unsigned int seed = 1)
{
    std::mt19937 dice(seed);
    std::uniform_real_distribution<double> off(-jitter, jitter);
    Run run;

    ReiPan_StepPlan(g_now, frame, 0);           /* the last tick of a phase at 30 */
    const uint64_t begin = g_now;
    double state = 0, shown = 0;
    uint64_t before = begin;

    for (int i = 1; i <= count; i++)
    {
        const uint64_t due = begin + (uint64_t)((i + off(dice)) * kSecond / hz);
        const ReiPan_StepPicture picture = ReiPan_StepPlan(due, frame, 1);

        CHECK(picture.share >= 0.0f && picture.share < 1.0f);
        if (picture.whole != 0)
        {
            state += 1;
            run.whole++;
            run.twice += picture.share > 0.0f;
        }
        const double at = state + picture.share;
        CHECK(at >= shown);                     /* never backwards */
        /* It moved by the time that passed, but for the rounding to a tick. */
        run.worst = std::max(run.worst, std::fabs((at - shown) - (double)(due - before) / (double)frame));
        shown = at;
        before = due;
        run.pictures++;
    }
    run.seconds = (double)(before - begin) / kSecond;
    run.moved = shown;
    g_now = before;
    return run;
}

/* Any phase that is not on the list: one whole tick a picture, whatever the
 * wait took. */
static void WholeOnly()
{
    std::mt19937 dice(3);
    const unsigned int start = ReiPan_StepFrames();
    for (int i = 0; i < 100000; i++)
    {
        g_now += dice() % 2000000;
        const ReiPan_StepPicture picture = ReiPan_StepPlan(g_now, dice() % 9 ? kNtsc : 0, 0);
        CHECK(picture.whole == 1 && picture.share == 0.0f);
        ReiPan_StepBeginWhole();
        CHECK(ReiPan_StepShare() == 1.0f && ReiPan_StepIsPartial() == 0);
        const float k = (float)((int)(dice() % 4000) - 2000) / 997.0f;
        CHECK(ReiPan_StepEase(k) == k && ReiPan_StepDecay(k) == k);
        CHECK(ReiPan_StepCount(i) == (float)i);
    }
    CHECK(ReiPan_StepFrames() - start == 100000u);
}

/* Multiples of the game's rate: whole ticks land on pictures, none drawn twice. */
static void EvenRates()
{
    for (const int times : {1, 2, 3, 4, 5, 8})
    {
        const Run run = Show(30.0 * times, kNtsc, 60000);
        CHECK(run.whole == 60000 / times && run.twice == 0);
        CHECK(run.worst < 0.001);
        const Run pal = Show(25.0 * times, kPal, 60000);
        CHECK(pal.whole == 60000 / times && pal.twice == 0);
    }
}

/* All the others, and displays a little off: the right speed, evenly. */
static void OtherRates()
{
    std::printf("     Hz  game    ticks/s  speed   drawn twice   worst step error\n");
    for (const uint64_t frame : {kNtsc, kPal})
    {
        for (const double hz : {48.0, 50.0, 59.94, 60.0, 61.0, 75.0, 90.0, 100.0, 119.88, 144.0, 165.0, 240.0, 360.0})
        {
            const Run run = Show(hz, frame, 200000);
            const double speed = run.moved * (double)frame / kSecond / run.seconds;
            std::printf("%7.2f  %s  %7.3f  %.4f  %10.1f%%  %.4f\n", hz, frame == kPal ? "PAL " : "NTSC",
                        run.whole / run.seconds, speed, 100.0 * run.twice / run.whole, run.worst);
            CHECK(std::fabs(speed - 1.0) < 1.0 / 128);
            CHECK(run.worst <= 1.0 / 128 + 0.0001);
        }
    }
    /* What it is for: 59.94 Hz costs one drawing a tick. */
    CHECK(Show(59.94, kNtsc, 200000).twice == 0);
}

/* Pictures that come when they like (VRR), and noisy times. */
static void Unsteady()
{
    /* Up to 1.8 pictures apart; from 54 Hz that stays inside a frame. */
    for (unsigned int seed = 1; seed < 40; seed++)
    {
        const double hz = 50.0 + seed * 5.3;
        const Run run = Show(hz, kNtsc, 20000, 0.4, seed);
        CHECK(run.worst <= 1.0 / 128 + 0.0001);
        CHECK(std::fabs(run.moved * (double)kNtsc / kSecond / run.seconds - 1.0) < 1.0 / 128);
    }
}

/* Too slow for 30: a whole tick a picture, never two, and no debt after. */
static void TooSlow()
{
    for (const double hz : {14.0, 10.0, 1.0})
    {
        const Run run = Show(hz, kNtsc, 2000);
        CHECK(run.whole == 2000 && run.twice == 0);
    }
    /* Around 30 with gaps over a frame long: slower, never faster. */
    const Run rough = Show(33.0, kNtsc, 20000, 0.4);
    CHECK(rough.moved * (double)kNtsc / kSecond <= rough.seconds * (1.0 + 1.0 / 128));

    ReiPan_StepPlan(g_now, kNtsc, 0);
    g_now += (uint64_t)(5 * kSecond);           /* a hitch */
    CHECK(ReiPan_StepPlan(g_now, kNtsc, 1).whole == 1);
    CHECK(ReiPan_StepPlan(g_now + kNtsc / 2, kNtsc, 1).whole == 0);
    CHECK(ReiPan_StepPlan(g_now + kNtsc, kNtsc, 1).whole == 1);
    /* A time that goes back shows the last tick again. */
    const ReiPan_StepPicture back = ReiPan_StepPlan(g_now, kNtsc, 1);
    CHECK(back.whole == 0 && back.share == 0.0f);
    g_now += 2 * kNtsc;
}

/* A partial step from S(n) by p, then by 1 - p more, ends where the whole tick
 * does; p = 0 moves nothing; whole ticks get their own numbers back. */
static void Helpers()
{
    for (const float k : {0.05f, 0.12f, 0.5f, 0.9f, 0.95f, 1.0f})
    {
        for (float p = 0.0f; p < 1.0f; p += 0.0625f)
        {
            ReiPan_StepBeginPartial(p);
            CHECK(ReiPan_StepIsPartial() == 1 && ReiPan_StepShare() == p);
            /* The drawing does whole steps even here. */
            CHECK(ReiPan_StepMoving() == 0 && ReiPan_StepMove() == 1.0f);
            CHECK(ReiPan_StepEase(k) == k && ReiPan_StepDecay(k) == k && ReiPan_StepOver(3.0f) == 3.0f);
            ReiPan_StepMoveBegin();
            CHECK(ReiPan_StepMoving() == 1 && ReiPan_StepMove() == p);
            CHECK(ReiPan_StepCount(7) == 7.0f + p);
            const float ease = ReiPan_StepEase(k), decay = ReiPan_StepDecay(k);
            CHECK(p > 0.0f || (ease == 0.0f && decay == 1.0f));
            CHECK(ease >= 0.0f && ease <= 1.0f && (k == 1.0f || ease <= k + 1.0e-6f));
            if (p > 0.0f)
            {
                CHECK(std::fabs(1.0f / ReiPan_StepOver(1.0f / k) - ease) < 1.0e-5f);
            }
            /* Following something steadily, it goes on evenly behind it. */
            const float lag = (1.0f - k) / k;
            CHECK(std::fabs(ReiPan_StepFollow(10.0f - lag, 10.0f, 10.0f + p, k) - (10.0f - lag + p)) < 1.0e-4f);
            ReiPan_StepMoveEnd();
            ReiPan_StepBeginPartial(1.0f - p);
            ReiPan_StepMoveBegin();
            if (p > 0.0f)
            {
                CHECK(std::fabs(decay * ReiPan_StepDecay(k) - k) < 1.0e-5f);
                CHECK(std::fabs((1 - ease) * (1 - ReiPan_StepEase(k)) - (1 - k)) < 1.0e-5f);
            }
            ReiPan_StepMoveEnd();
            ReiPan_StepEndPartial();
            CHECK(ReiPan_StepFollow(2.0f, 5.0f, 7.0f, k) == 2.0f + (7.0f - 2.0f) * k);
            CHECK(ReiPan_StepEase(k) == k && ReiPan_StepDecay(k) == k && ReiPan_StepShare() == 1.0f);
        }
    }
    /* Odd arguments stay finite, and in range at the edges of the share. */
    for (const float k : {-2.0f, -0.5f, 0.0f, 1.5f})
    {
        for (const float p : {-1.0f, 0.0f, 0.3f, 1.0f, 2.0f})
        {
            ReiPan_StepBeginPartial(p);
            ReiPan_StepMoveBegin();
            CHECK(ReiPan_StepShare() >= 0.0f && ReiPan_StepShare() < 1.0f);
            CHECK(std::isfinite(ReiPan_StepEase(k)) && std::isfinite(ReiPan_StepDecay(k)));
            ReiPan_StepMoveEnd();
        }
    }
    const unsigned int frames = ReiPan_StepFrames();
    ReiPan_StepBeginPartial(0.5f);
    ReiPan_StepEndPartial();
    CHECK(ReiPan_StepFrames() == frames);       /* partial steps are not counted */
}

int main()
{
    WholeOnly();
    EvenRates();
    OtherRates();
    Unsteady();
    TooSlow();
    Helpers();
    std::printf(g_failed ? "%d checks FAILED\n" : "all checks passed\n", g_failed);
    return g_failed != 0;
}
