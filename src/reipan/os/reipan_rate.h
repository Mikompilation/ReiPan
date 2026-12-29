#ifndef REIPAN_RATE_H
#define REIPAN_RATE_H

#ifdef __cplusplus
extern "C" {
#endif

/*
 * How many of the pictures asked for are drawn (native-fps.md, stage 8): every
 * one, every second, every third.  The smallest of these strides that the last
 * pictures would have fitted, because fewer that come evenly look better than
 * more that do not.  After MioPan's miopan_rate.h.
 *
 * Nothing here reads a clock; tools/replay/rate_test.cpp drives it alone.
 */

/* A picture took `busy` seconds of work.  `whole`: a tick was part of it. */
void ReiPan_RateWorked(double busy, int whole);

/* The stride for pictures `slot` seconds apart.  Never beyond `most`; where
 * `even` is not 0 a tick is that many slots, and only strides that divide it are
 * used, so that every tick still falls on a picture. */
int ReiPan_RateStride(double slot, int most, int even);

/* Start over: another rate was asked for. */
void ReiPan_RateForget(void);

#ifdef __cplusplus
}
#endif

#endif /* REIPAN_RATE_H */
