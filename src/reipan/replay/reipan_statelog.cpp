/* ==========================================================================
 *  reipan_statelog.cpp  (the game state, one row a tick -- reipan_replay.h)
 *
 *  After MioPan's.  Two kinds of column.  The named ones are values a person
 *  can read and a comparison at another tick rate can allow a tolerance on:
 *  where everybody stands, what they are doing, the camera.  The `save.*` ones
 *  are a hash each of the blocks save_game_data[] lists -- the game's own
 *  inventory of the state that matters -- so a difference nobody thought to
 *  log still shows, under the name of the module it is in.  `ene*.all` does
 *  the same for a ghost's whole work.
 * ======================================================================== */

#include "reipan_replay.h"

#include "../os/reipan_rand.h"
#include "../reipan_memory.h"
#include "../../common/heapctrl.h"
#include "../../graphics/graph3d/gra3d.h"
#include "../../ingame/cat/cat_ctrl.h"
#include "../../ingame/enemy/ene_main.h"
#include "../../ingame/event/prg/ev_exe.h"
#include "../../ingame/event/prg/ev_open.h"
#include "../../ingame/ingame_wrk.h"
#include "../../ingame/map/MapLBuff.h"
#include "../../ingame/photo/n_plyr_camera.h"
#include "../../ingame/photo/photo_obj.h"
#include "../../ingame/plyr/player.h"
#include "../../main/gphase.h"
#include "../../system/mc/dat/save_data.h"
#include "../../system/os/sys_heap.h"
#include "../../system/pad/pad.h"

#include <SDL3/SDL.h>

#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace
{

/* save_game_data[]'s order. */
const char *const kSaveNames[] = {
    "Item", "MemoWrk", "MemoFlg", "DocFlag", "DevelopFilm", "EvChangeCtrl",
    "EvGhostTbl", "EvExeCtrl", "EvCtrlCenter", "ev_se", "EvTimerCtrl", "EvWrk",
    "EvSaveStream", "map_bgm", "EvSaveScreenEffect", "EvSaveEffDither",
    "EvDreamPlayer", "OptionWrk", "CandleControl", "FinderState", "FinderSlot",
    "SoulList", "SoulListBonus", "FinderBank", "Puzzle", "Mission", "SleepFlg",
    "IngameWrk", "PlyrWrk", "PhotoObjFlg", "PhotoObjSlot", "EneIdFlg0",
    "EneIdFlg1", "EneIdFlg2", "MapArea", "Lens", "PhotoMode", "PhotoFilm",
    "AlbumSaveDisp", "CineProjector", "CineFlag", "CassetteHeard", "Tel",
    "RandGhost", "NightStartPos", "AlbumIngame", "ScreenEffectParam",
    "MapAreaData", "FurnSave", "DoorStat", "EvPriCtrl", "MapLBuff",
    "MapLightReg", "MapSnap", "PlyrCamera", "Cat", "PlyrEquipLv", "EvQueue",
    "MarkEventFlag", "Radio",
};
static_assert(SDL_arraysize(kSaveNames) + 1 == SDL_arraysize(save_game_data),
              "a name for every block of save_game_data[]");

FILE *g_log = nullptr;
std::string g_row;
bool g_header = false;

void Put(const char *name, const char *format, ...)
{
    char text[64];
    if (g_header)
    {
        SDL_strlcpy(text, name, sizeof(text));
    }
    else
    {
        va_list args;
        va_start(args, format);
        SDL_vsnprintf(text, sizeof(text), format, args);
        va_end(args);
    }
    if (!g_row.empty())
    {
        g_row += '\t';
    }
    g_row += text;
}

/* Nine digits bring a float back exactly. */
void PutFloat(const char *name, float value)
{
    Put(name, "%.9g", (double)value);
}

void PutVector(const std::string &prefix, const float *v)
{
    static const char *const kAxes[3] = {".x", ".y", ".z"};
    for (int i = 0; i < 3; i++)
    {
        PutFloat((prefix + kAxes[i]).c_str(), v[i]);
    }
}

/* Where the host pointers of a block are: from `start`, every `stride` bytes,
 * at these offsets.  Where the emulated RAM, the program and the C++ objects are changes
 * every run, so they cannot go into a hash as they stand -- and nothing else
 * may be taken for one: a pair of counters looks the same. */
struct Pointers
{
    int stride;
    std::vector<int> at;
    int start;
};

template <typename T> int Within(const T *base, const void *field)
{
    return (int)((const char *)field - (const char *)base);
}

template <typename T> void AddRun(Pointers *out, const T *base, const void *first, int count)
{
    for (int i = 0; i < count; i++)
    {
        out->at.push_back(Within(base, first) + i * (int)sizeof(void *));
    }
}

const Pointers &GhostPointers()
{
    static const Pointers pointers = [] {
        const ENE_WRK *g = &ene_wrk[0];
        Pointers p = {(int)sizeof(ENE_WRK), {}, 0};
        AddRun(&p, g, &g->alg.comm_add_top, 1);
        AddRun(&p, g, &g->alg.stack_b[0], 16);
        AddRun(&p, g, &g->alg.stack_p, 1);
        AddRun(&p, g, &g->alg.bcomm_add_top, 1);
        AddRun(&p, g, &g->alg.bcomm_add, 1);
        AddRun(&p, g, &g->alg.comm_add, 1);
        AddRun(&p, g, &g->alg.cur, 1);
        AddRun(&p, g, &g->dat, 1);
        AddRun(&p, g, &g->adat, 1);
        AddRun(&p, g, &g->target, 1);
        AddRun(&p, g, &g->cmn, 1);
        AddRun(&p, g, &g->fly[0][0], 15);
        AddRun(&p, g, &g->eff.deform[0], 2);
        AddRun(&p, g, &g->eff.light, 1);
        AddRun(&p, g, &g->eff.obj[0], 2);
        AddRun(&p, g, &g->eff_dat, 1);
        AddRun(&p, g, &g->rg.row, 1);
        AddRun(&p, g, &g->rg.zone, 1);
        AddRun(&p, g, &g->tpos, 1);
        AddRun(&p, g, &g->mot_scr, 1);
        AddRun(&p, g, &g->watch, 1);
        AddRun(&p, g, &g->mdl, 1);
        AddRun(&p, g, &g->fx, 1);
        AddRun(&p, g, &g->route[0], 3);
        return p;
    }();
    return pointers;
}

/* The save blocks that hold any.  One missing here differs from the tick it is
 * set, but not always between two runs of one program file: Windows loads that
 * at the same place until the machine restarts.  replay.py's check therefore
 * makes its second playback with a copy under another name. */
const Pointers *SavePointers(const char *name)
{
    static const std::map<std::string, Pointers> pointers = [] {
        std::map<std::string, Pointers> all;
        static const PLYR_WRK rei = {};
        Pointers p = {(int)sizeof(PLYR_WRK), {}, 0};
        AddRun(&p, &rei, &rei.mdl, 1);
        AddRun(&p, &rei, &rei.acs_mdl[0], 4);
        AddRun(&p, &rei, &rei.mdl_fx, 1);
        AddRun(&p, &rei, &rei.ladder, 1);
        all["PlyrWrk"] = p;
        all["IngameWrk"] = {(int)sizeof(INGAME_WRK), {(int)offsetof(INGAME_WRK, plyr_wrk)}};
        all["EvExeCtrl"] = {(int)sizeof(EV_EXE_CTRL), {(int)offsetof(EV_EXE_CTRL, event_addr),
                                                       (int)offsetof(EV_EXE_CTRL, args)}};
        all["EvCtrlCenter"] = {(int)sizeof(EV_CTRL_CENTER),
                               {(int)offsetof(EV_CTRL_CENTER, exe_addr)}};
        static const CAT_WRK cat = {};
        p = {(int)sizeof(CAT_WRK), {}, 0};
        AddRun(&p, &cat, &cat.mdl, 1);
        AddRun(&p, &cat, &cat.mdl2, 1);
        AddRun(&p, &cat, &cat.acs, 1);
        all["Cat"] = p;
        const PLYR_CAMERA_WRK *npc = &plyr_camera.wrk[0];
        p = {(int)sizeof(PLYR_CAMERA_WRK), {}, (int)offsetof(PLYR_CAMERA_SAVE, wrk)};
        AddRun(&p, npc, &npc->mdl, 1);
        AddRun(&p, npc, &npc->acs[0], 4);
        all["PlyrCamera"] = p;
        all["MapLBuff"] = {(int)sizeof(MAP_LBUFF), {(int)offsetof(MAP_LBUFF, put)}, 0};
        all["PhotoObjSlot"] = {(int)sizeof(PHOTO_OBJ_SLOT), {(int)offsetof(PHOTO_OBJ_SLOT, eff)}};
        return all;
    }();
    const auto found = pointers.find(name);
    return found != pointers.end() ? &found->second : nullptr;
}

/* FNV-1a, a word at a time.  A pointer into the emulated RAM goes in as the
 * place it points to; any other only as there or not. */
uint64_t HashBlock(const void *block, int size, const Pointers *pointers)
{
    static std::vector<unsigned char> copy;
    copy.assign((const unsigned char *)block, (const unsigned char *)block + size);
    if (pointers != nullptr)
    {
        for (int row = pointers->start; row + pointers->stride <= size; row += pointers->stride)
        {
            for (const int at : pointers->at)
            {
                const void *pointer;
                std::memcpy(&pointer, &copy[(size_t)(row + at)], sizeof(pointer));
                uintptr_t word = ReiPan_GetPs2Address(pointer);
                if (pointer != nullptr && word == 0)
                {
                    word = 1;
                }
                std::memcpy(&copy[(size_t)(row + at)], &word, sizeof(word));
            }
        }
    }

    uint64_t hash = 1469598103934665603ull;
    for (int at = 0; at < size; at += 8)
    {
        uint64_t word = 0;
        std::memcpy(&word, &copy[(size_t)at], (size_t)SDL_min(8, size - at));
        hash = (hash ^ word) * 1099511628211ull;
        hash ^= hash >> 32;
    }
    return hash;
}

void PutHash(const std::string &name, const void *block, int size,
             const Pointers *pointers = nullptr)
{
    Put(name.c_str(), "%016llx",
        g_header || block == nullptr || size <= 0
            ? 0ull : (unsigned long long)HashBlock(block, size, pointers));
}

void PutPlayer()
{
    static const PLYR_WRK kNobody = {};
    const PLYR_WRK &rei = ingame_wrk.plyr_wrk != nullptr ? *ingame_wrk.plyr_wrk : kNobody;

    Put("plyr.no", "%d", ingame_wrk.b00);
    PutVector("plyr.pos", rei.pos);
    PutFloat("plyr.rot", rei.rot[1]);
    PutVector("plyr.move", rei.move_last);
    Put("plyr.mode", "%d", rei.mode);
    Put("plyr.status", "%d", rei.status);
    Put("plyr.flags", "%llx", (unsigned long long)rei.flags);
    Put("plyr.hp", "%d", rei.hp);
    Put("plyr.anime", "%d", rei.anime_no);
    Put("plyr.step", "%d", rei.anime_step);
    PutFloat("plyr.pitch", rei.finder_pitch);
    PutFloat("plyr.finder.x", rei.finder_x);
    PutFloat("plyr.finder.y", rei.finder_y);
    Put("plyr.mh", "%d", rei.mh_no);
}

void PutGhost(int i)
{
    const ENE_WRK &ghost = ene_wrk[i];
    const std::string who = "ene" + std::to_string(i);
    Put((who + ".state").c_str(), "%d", ghost.state);
    Put((who + ".type").c_str(), "%d", ghost.type); /* 2 = a special one */
    Put((who + ".id").c_str(), "%d", ghost.id);
    Put((who + ".act").c_str(), "%d", ghost.act_no);
    Put((who + ".anime").c_str(), "%d", ghost._554);
    Put((who + ".hp").c_str(), "%d", ghost.hp);
    Put((who + ".flags").c_str(), "%llx", (unsigned long long)ghost.flags);
    Put((who + ".job").c_str(), "%d", ghost.alg.job_no);
    Put((who + ".alpha").c_str(), "%d", ghost.alpha);
    PutFloat((who + ".wait").c_str(), ghost.alg.wait_time);
    PutFloat((who + ".rate").c_str(), ghost.step);
    PutVector(who + ".pos", ghost.pos);
    PutFloat((who + ".rot").c_str(), ghost.rot[1]);
    PutHash(who + ".all", &ghost, sizeof(ghost), &GhostPointers());
}

void BuildRow(unsigned int tick)
{
    const GPHASE_NODE *leaf = GetGPhaseCtrl()->leaf;
    const PAD_WRK &pad = pad_wrk[0];

    g_row.clear();
    Put("tick", "%u", tick);
    Put("phase", "%d", leaf != nullptr ? leaf->id : -1);
    Put("area", "%d", ingame_wrk.plyr_wrk != nullptr ? GetPlyrAreaNo() : -1);
    Put("chapter", "%d", ingame_wrk.b02);
    Put("rand", "%llx", ReiPan_RandState());
    /* Files and models are held here: a load that came another way shows. */
    Put("heap", "%d", g_header ? 0 : heapCtrlQueryMaxOneSize(GetSystemHeapWrkP()));

    Put("pad", "%x", pad.held);
    /* What code that counts presses and holds is told. */
    Put("pad.trg", "%x", pad.trg);
    Put("pad.rpt", "%x", pad.rpt);
    PutHash("pad.cnt", pad.cnt, sizeof(pad.cnt));
    PutHash("pad.stick", pad.an_cnt, sizeof(pad.an_cnt));

    PutPlayer();
    PutVector("cam.eye", gra3dcamGetPosition());
    PutVector("cam.at", gra3dcamGetTarget());
    PutFloat("cam.fov", gra3dcamGetFov());

    for (int i = 0; i < ENE_WRK_MAX; i++)
    {
        PutGhost(i);
    }

    for (int i = 0; save_game_data[i] != nullptr; i++)
    {
        void *block = nullptr;
        const int size = g_header ? 0 : save_game_data[i](&block);
        PutHash(std::string("save.") + kSaveNames[i], block, size,
                SavePointers(kSaveNames[i]));
    }
    g_row += '\n';
}

} // namespace

extern "C" void ReiPan_StateLogTick(unsigned int tick)
{
    static bool opened = false;
    if (!opened)
    {
        opened = true;
        const char *path = SDL_getenv("REIPAN_STATE_LOG");
        if (path == nullptr || path[0] == '\0')
        {
            return;
        }
        g_log = static_cast<FILE *>(ReiPan_ReplayOpenFile(path, "wb"));
        if (g_log == nullptr)
        {
            SDL_Log("ReiPan replay: cannot write the state log %s", path);
            return;
        }
        g_header = true;
        BuildRow(tick);
        std::fwrite(g_row.data(), 1, g_row.size(), g_log);
        g_header = false;
    }
    if (g_log == nullptr)
    {
        return;
    }
    BuildRow(tick);
    std::fwrite(g_row.data(), 1, g_row.size(), g_log);
}
