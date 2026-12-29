/* ==========================================================================
 *  reipan_rate.cpp  (the most pictures that come evenly)
 * ======================================================================== */

#include "reipan_rate.h"

namespace
{

constexpr int kWindow = 64;

/* The last pictures' work, since the stride last changed.  One with a tick in it does more, so the two are
 * looked at apart: either being late shows. */
struct Work
{
    double busy[kWindow];
    int count;

    void Note(double seconds) { busy[count++ % kWindow] = seconds; }
    int Seen() const { return count < kWindow ? count : kWindow; }

    /* The share of them that took longer than `seconds`. */
    double Over(double seconds) const
    {
        int over = 0;
        for (int i = 0; i < Seen(); i++)
        {
            over += busy[i] > seconds ? 1 : 0;
        }
        return Seen() != 0 ? (double)over / Seen() : 0.0;
    }
};
Work g_between;
Work g_whole;

constexpr int kShortHold = 60;
constexpr int kLongHold = 1800;

int g_stride = 1;
int g_ticks = 0;            /* since the stride last changed             */
int g_hold = kShortHold;    /* ... and how many to sit out before a rise */
bool g_rose = false;        /* the last change was to more pictures      */

bool Allowed(int stride, int most, int even)
{
    return stride == 1 || (stride <= most && (even == 0 || even % stride == 0));
}

bool Fits(double time, double late)
{
    return g_between.Over(time) <= late && g_whole.Over(time) <= late * 2.0;
}

void Change(int stride)
{
    g_rose = stride < g_stride;
    g_stride = stride;
    g_ticks = 0;
    /* What was slow may be over, as a load is.  Where every picture is a tick
     * nothing is then known of the others; trying is the way to find out. */
    g_between.count = 0;
    g_whole.count = 0;
}

} // namespace

extern "C" {

void ReiPan_RateWorked(double busy, int whole)
{
    (whole != 0 ? g_whole : g_between).Note(busy);
    g_ticks += whole != 0 ? 1 : 0;
}

int ReiPan_RateStride(double slot, int most, int even)
{
    if (!Allowed(g_stride, most, even))
    {
        Change(1);
    }

    if (g_ticks >= 16 && !Fits(slot * g_stride, 0.1))
    {
        /* One step at a time: a load is over before it comes to the last. */
        int stride = g_stride + 1;
        while (stride < most && !Allowed(stride, most, even))
        {
            stride++;
        }
        if (Allowed(stride, most, even))
        {
            /* A rise that did not last is not worth trying again soon. */
            g_hold = g_rose && g_ticks < 300 ? g_hold * 2 : kShortHold;
            g_hold = g_hold > kLongHold ? kLongHold : g_hold;
            Change(stride);
        }
    }
    else if (g_ticks >= g_hold && g_whole.Seen() == kWindow)
    {
        for (int stride = 1; stride < g_stride; stride++)
        {
            if (Allowed(stride, most, even) && Fits(slot * stride * 0.9, 0.05))
            {
                Change(stride);
                break;
            }
        }
    }
    return g_stride;
}

void ReiPan_RateForget(void)
{
    g_hold = kShortHold;
    Change(1);
}

} // extern "C"
