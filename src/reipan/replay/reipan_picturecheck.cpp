/* ==========================================================================
 *  reipan_picturecheck.cpp  (does a picture between ticks show what it should)
 *
 *  REIPAN_PICTURE_CHECK=<file>: one row for every picture between two ticks,
 *  with how far it is from the one its tick showed, and one with share 0 for
 *  the tick's.  REIPAN_PICTURE_SAVE=<tick> keeps that one as <file>.saved.png
 *  and the last one before the next as <file>.saved.between.png.  Whatever has not been
 *  given a movement of its own has to be the same, pixel for pixel; a
 *  difference there is a flicker.  The furthest pair so far is kept beside the
 *  file as <file>.tick.png and <file>.between.png.
 *
 *  The last column names the tick's picture, to compare runs at different
 *  rates with (tools/replay/pictures.py).
 *
 *  Compared is the game's own 640x448 picture, read back from the graphics
 *  card each time, so this is slow.
 * ======================================================================== */

#include "reipan_replay.h"

#include "../os/reipan_step.h"
#include "../rendering/reipan_renderer.h"

#include "ingame/ingame_wrk.h"      /* ingame_wrk */
#include "ingame/plyr/player.h"     /* GetPlyrAreaNo */

#include <SDL3/SDL.h>

#include <cstdio>
#include <string>
#include <vector>

namespace
{

constexpr int kWidth = 640;
constexpr int kHeight = 448;
/* A channel off by this much or less is rounding. */
constexpr int kNear = 2;

using Picture = std::vector<unsigned char>;

FILE *g_file = nullptr;
std::string g_path;
Picture g_tick;
bool g_tick_read = false;
int g_worst = 0;

bool Read(Picture &picture)
{
    picture.resize((size_t)kWidth * kHeight * 4);
    return ReiPan_RendererReadbackScreen(picture.data(), kWidth, 0, 0, kWidth, kHeight,
                                         kWidth, kHeight) != 0;
}

void Save(Picture picture, const char *which)
{
    for (size_t i = 3; i < picture.size(); i += 4)
    {
        picture[i] = 0xff;
    }
    SDL_Surface *surface = SDL_CreateSurfaceFrom(kWidth, kHeight, SDL_PIXELFORMAT_RGBA32,
                                                 picture.data(), kWidth * 4);
    if (surface != nullptr)
    {
        SDL_SavePNG(surface, (g_path + which).c_str());
        SDL_DestroySurface(surface);
    }
}

bool Wanted()
{
    const char *save = SDL_getenv("REIPAN_PICTURE_SAVE");
    return save != nullptr && (unsigned int)SDL_atoi(save) == ReiPan_StepFrames();
}

void Row(float share, int pixels, int most)
{
    std::fprintf(g_file, "%u\t%d\t%.3f\t%d\t%d\t%08x\n", ReiPan_StepFrames(),
                 ingame_wrk.plyr_wrk != nullptr ? GetPlyrAreaNo() : -1,
                 (double)share, pixels, most,
                 (unsigned int)SDL_crc32(0, g_tick.data(), g_tick.size()));
    std::fflush(g_file);
}

} // namespace

extern "C" {

void ReiPan_PictureCheck(int between)
{
    static bool opened = false;
    if (!opened)
    {
        opened = true;
        const char *path = SDL_getenv("REIPAN_PICTURE_CHECK");
        if (path != nullptr && path[0] != '\0')
        {
            g_path = path;
            g_file = static_cast<FILE *>(ReiPan_ReplayOpenFile(path, "wb"));
        }
        if (g_file != nullptr)
        {
            std::fputs("tick\tarea\tshare\tpixels\tmost\thash\n", g_file);
        }
    }
    if (g_file == nullptr)
    {
        return;
    }
    if (!between)
    {
        g_tick_read = Read(g_tick);
        if (g_tick_read)
        {
            Row(0.0f, 0, 0);
            if (Wanted())
            {
                Save(g_tick, ".saved.png");
            }
        }
        return;
    }

    Picture picture;
    if (!g_tick_read || !Read(picture))
    {
        return;
    }
    int pixels = 0;
    int most = 0;
    for (size_t i = 0; i < picture.size(); i += 4)
    {
        int off = 0;
        for (size_t k = i; k < i + 3; k++)
        {
            off = SDL_max(off, SDL_abs((int)picture[k] - (int)g_tick[k]));
        }
        pixels += off > kNear ? 1 : 0;
        most = SDL_max(most, off);
    }
    Row(ReiPan_StepLastShare(), pixels, most);
    if (Wanted())
    {
        Save(picture, ".saved.between.png");
    }
    if (pixels > g_worst)
    {
        g_worst = pixels;
        Save(g_tick, ".tick.png");
        Save(picture, ".between.png");
    }
}

} // extern "C"
