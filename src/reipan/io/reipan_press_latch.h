#ifndef REIPAN_PRESS_LATCH_H
#define REIPAN_PRESS_LATCH_H

/*
 * Presses for a game that looks once a tick.
 *
 * The game finds a press by comparing two ticks, so whatever goes down and up
 * between them is not there, and a button let go and pressed again looks held.
 * This is told every change that is seen in between and owes the game each
 * press: a tick with the button down, after one with it up.  One bit a button.
 * At most one press a button is owed; nobody taps faster than that.
 *
 * With nothing seen in between it answers the state it is given.
 */
class ReiPan_PressLatch
{
public:
    /* The buttons down at this moment, between two ticks. */
    void Saw(unsigned int down)
    {
        owed_ |= down & ~seen_;
        seen_ = down;
    }

    /* Presses known to have happened, whatever they were seen as. */
    void Owe(unsigned int pressed) { owed_ |= pressed; }

    /* The buttons down now, and what this tick is to be told. */
    unsigned int Tick(unsigned int down)
    {
        Saw(down);
        const unsigned int again = owed_ & told_;   /* up first, down next tick */
        const unsigned int now = owed_ & ~told_;
        owed_ = again;
        told_ = (down | now) & ~again;
        return told_;
    }

    /* Nothing down and nothing owed: something else has the controls. */
    void Clear() { seen_ = owed_ = told_ = 0; }

private:
    unsigned int seen_ = 0;     /* the last state seen      */
    unsigned int owed_ = 0;     /* presses not told yet     */
    unsigned int told_ = 0;     /* what the last tick heard */
};

#endif /* REIPAN_PRESS_LATCH_H */
