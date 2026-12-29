/* ==========================================================================
 *  reipan_motionlog.cpp  (where things are in every picture)
 *
 *  REIPAN_MOTION_LOG=<file>: one row for every picture of normal play, the
 *  ticks' with share 0, with what a picture between two ticks moves: the
 *  player's place, facing and some of her joints, the camera and the
 *  flashlight.  tools/replay/motion.py reads it.
 *
 *  <file>.parts: a line for each point of everything else that moves: the
 *  enemies' and NPCs' and the cat's joints, the flies, and on all models, the
 *  furniture's too, some points of each cloth and chain and the springs.
 * ======================================================================== */

#include "reipan_replay.h"

#include "../os/reipan_step.h"

#include "graphics/graph3d/gra3d.h"
#include "graphics/motion/motion.h"
#include "graphics/motion_model_manager.h"
#include "graphics/model_builder.h"
#include "ingame/cat/cat_ctrl.h"
#include "ingame/char_model.h"
#include "ingame/enemy/ene_main.h"
#include "ingame/enemy/fly_ctrl.h"
#include "ingame/ingame_wrk.h"
#include "ingame/map/MapObjWrk.h"
#include "ingame/photo/n_plyr_camera.h"
#include "ingame/plyr/acs_model.h"
#include "ingame/plyr/player.h"
#include "ingame/plyr/plyr_sub.h"

#include <SDL3/SDL.h>

#include <cstdio>
#include <string>

namespace
{

FILE *g_file = nullptr;
FILE *g_parts = nullptr;

/* Head, chest, a hand and a foot. */
constexpr int kJoints[] = {15, 1, 7, 11, 24};

void Three(const float *v)
{
    std::fprintf(g_file, "\t%.4f\t%.4f\t%.4f", (double)v[0], (double)v[1], (double)v[2]);
}

void Part(const char *owner, int no, const char *what, int index, int point, const float *v)
{
    std::fprintf(g_parts, "%u\t%.4f\t%s%d.%s%d.%d\t%.4f\t%.4f\t%.4f\n", ReiPan_StepFrames(),
                 ReiPan_StepIsPartial() ? (double)ReiPan_StepShare() : 0.0, owner, no, what, index, point,
                 (double)v[0], (double)v[1], (double)v[2]);
}

void Model(const char *owner, int no, GameModel *model, ModelManager *mot, int bones)
{
    if (mot == nullptr && model != nullptr)
    {
        mot = model->mot;
    }
    const MotionModelManager *all = dynamic_cast<const MotionModelManager *>(mot);
    if (all == nullptr)
    {
        return;
    }
    if (bones != 0 && all->bmd_mot != nullptr)
    {
        const SGDCOORDINATE *coord = all->ani_ctrl->GetCoord(0);
        const int count = all->bmd_mot->GetBoneNum();
        for (int i = 0; i <= count; i += 1 + count / bones)
        {
            Part(owner, no, "bone", 0, i, coord[i].matLocalWorld[3]);
        }
    }
    for (int i = 0; all->cloth_mot != nullptr && i < all->cloth_num; i++)
    {
        ClothMotion *cloth = all->cloth_mot[i];
        if (cloth == nullptr || cloth->settled == 0 || cloth->stepped == 0)
        {
            continue;
        }
        for (int k = 1; k < 4; k++)
        {
            const int at = cloth->num_point * k / 4;
            if (cloth->point[at].off != 0)
            {
                continue;
            }
            sceVu0FVECTOR world;
            sceVu0ApplyMatrix(world, cloth->mat[CLOTH_MAT_WORLD + cloth->point[at].bone], cloth->point[at].pos);
            Part(owner, no, "cloth", i, at, world);
        }
    }
    for (int i = 0; all->shp_mot != nullptr && i < all->shp_num; i++)
    {
        const ShpPhysicsMotion *spring = dynamic_cast<const ShpPhysicsMotion *>(all->shp_mot[i]);
        if (spring != nullptr && spring->playing != 0)
        {
            Part(owner, no, "spring", i, 0, spring->offset);
        }
    }
    if (all->ccs != nullptr && all->ccs->point_num > 1)
    {
        const int last = all->ccs->point_num - 1;
        Part(owner, no, "chain", 0, last, all->ccs->point[last].pos);
        Part(owner, no, "chain", 0, last / 2, all->ccs->point[last / 2].pos);
    }
}

void Parts(const PLYR_WRK *plyr)
{
    Model("plyr", 0, plyr->mdl, nullptr, 0);
    for (int i = 0; i < 4; i++)
    {
        if (plyr->acs_mdl[i] != nullptr)
        {
            Model("acs", i, plyr->acs_mdl[i], nullptr, 0);
        }
    }
    for (int i = 0; i < ENE_WRK_MAX; i++)
    {
        const ENE_WRK *ene = &ene_wrk[i];
        if (ene->state == ENE_STATE_ACT && ene->mdl != nullptr && ene->_554 != 0xff
            && (ene->flags & 0x200000) == 0)
        {
            Model("ene", i, ene->mdl, nullptr, 5);
        }
    }
    for (s_char i = 0; i < 2; i++)
    {
        const PLYR_CAMERA_WRK *npc = GetPlyrCameraWrk(i);
        if (npc->ready != 0 && npc->visible != 0)
        {
            Model("npc", i, npc->mdl, nullptr, 5);
        }
    }
    const CAT_WRK *cat = CatGetWrk(0);
    if (cat->loaded != 0 && cat->visible != 0)
    {
        Model("cat", 0, cat->mdl, nullptr, 5);
        Model("cat", 1, cat->mdl2, nullptr, 5);
    }
    for (int i = 0; i < FLY_WRK_NUM; i++)
    {
        if (FlyWrkPlace(i) != nullptr)
        {
            Part("fly", i, "place", 0, 0, FlyWrkPlace(i));
        }
    }
    for (int i = 0; i < MAP_OBJ_WRK_NUM; i++)
    {
        const MAP_OBJ_WRK *furn = MapObjWrkAt(i);
        if (furn != nullptr && furn->mdl.mot != nullptr && furn->mdl.mot->MovesBetween())
        {
            Model(furn->type == MAP_OBJ_TYPE_DOOR ? "door" : "furn", i, nullptr, furn->mdl.mot, 3);
        }
    }
}

} // namespace

extern "C" void ReiPan_MotionLog(void)
{
    static bool opened = false;
    if (!opened)
    {
        opened = true;
        const char *path = SDL_getenv("REIPAN_MOTION_LOG");
        if (path != nullptr && path[0] != '\0')
        {
            g_file = static_cast<FILE *>(ReiPan_ReplayOpenFile(path, "wb"));
            g_parts = static_cast<FILE *>(ReiPan_ReplayOpenFile((std::string(path) + ".parts").c_str(), "wb"));
        }
        if (g_file != nullptr)
        {
            std::fputs("tick\tshare\tarea\tmode\tflags\tanime\tmotion\tframe\tblend"
                       "\tx\ty\tz\tyaw\tpitch\tex\tey\tez\tdx\tdy\tdz\tfov\tlx\tly\tlz\tldx\tldy\tldz",
                       g_file);
            for (int joint : kJoints)
            {
                std::fprintf(g_file, "\tj%dx\tj%dy\tj%dz", joint, joint, joint);
            }
            std::fputc('\n', g_file);
        }
    }
    const PLYR_WRK *plyr = ingame_wrk.plyr_wrk;
    if (g_file == nullptr || plyr == nullptr || plyr->mdl == nullptr || plyr->_2e4 == 0)
    {
        return;
    }
    CharPlayerModel *mdl = static_cast<CharPlayerModel *>(plyr->mdl);
    if (mdl->mot == nullptr)
    {
        return;
    }
    const BoneMotion *motion = mdl->mot->GetBoneMotion();
    std::fprintf(g_file, "%u\t%.4f\t%d\t%d\t%llx\t%d\t%d\t%.3f\t%d", ReiPan_StepFrames(),
                 ReiPan_StepIsPartial() ? (double)ReiPan_StepShare() : 0.0, GetPlyrAreaNo(), plyr->mode,
                 (unsigned long long)plyr->flags, plyr->anime_no, motion->no,
                 (double)motion->frame, motion->blend);
    Three(plyr->pos);
    std::fprintf(g_file, "\t%.5f\t%.5f", (double)plyr->rot[1], (double)plyr->finder_pitch);
    const GRA3DCAMERA *cam = gra3dGetCamera();
    const float *to = gra3dcamGetDirection();
    Three(cam->matCoord[3]);
    Three(to);
    std::fprintf(g_file, "\t%.5f", (double)cam->fFov);
    Three(mdl->fl.vPosition);
    Three(mdl->fl.vDirection);
    for (int joint : kJoints)
    {
        sceVu0FVECTOR at = {0.0f, 0.0f, 0.0f, 1.0f};
        PlyrGetJointPos(joint, at, nullptr);
        Three(at);
    }
    std::fputc('\n', g_file);
    if (g_parts != nullptr)
    {
        Parts(plyr);
    }
}
