/*
 * Drives the port's own input code between ticks (reipan_step.h): pad.c,
 * libpad.cpp, reipan_input, _gyro, _game_mouse and _mouse_actions as the game
 * has them, on a gamepad SDL makes up and events made here.  The game around
 * them is the few stand-ins below.
 *
 *   python tools/replay/input_test.py      (after a release build)
 */

#include "ingame/ingame_wrk.h"
#include "ingame/plyr/player.h"
#include "main/gphase.h"
#include "reipan/gameplay/reipan_mouse_actions.h"
#include "reipan/io/reipan_game_mouse.h"
#include "reipan/io/reipan_gyro.h"
#include "reipan/io/reipan_input.h"
#include "reipan/io/reipan_press_latch.h"
#include "reipan/os/reipan_step.h"
#include "reipan/reipan_ui/reipan_ui.h"
#include "reipan/replay/reipan_replay.h"
#include "sdk/libpad.h"
#include "system/pad/pad.h"

#include <SDL3/SDL.h>

#include <cmath>
#include <cstring>
#include <random>

/* ---- stand-ins --------------------------------------------------------- */

INGAME_WRK ingame_wrk;
u_int pad_key[PAD_KEY_NUM];
static PLYR_WRK g_rei;
static bool g_playback;

void GPHASE_CTRL::Init() { root = leaf = nullptr; }
void GPHASE_CTRL::Term() {}
GPHASE_NODE::GPHASE_NODE(GPHASE_NODE *, short phase) { id = phase; state = GPHASE_STATE_RUN; }
GPHASE_CTRL *GetGPhaseCtrl(void) { static GPHASE_CTRL ctrl; return &ctrl; }
float g3dAtan2f(float x, float y) { return std::atan2(x, y); }
int IsLockTblOn(int) { return 0; }
namespace ReiPanUi { bool MainMenuBarVisible() { return false; } }
void ReiPan_HostPumpEvents(void) { SDL_PumpEvents(); }
void ReiPan_HostRunOnMainThread(void (*)(void *), void *) {}
void ReiPan_HapticsSetGamepad(SDL_Gamepad *) {}

extern "C" {
int ReiPan_LogPrintf(const char *, ...) { return 0; }
int ReiPan_MenuMouseHeld(int) { return 0; }
int ReiPan_MenuMouseClaimed(void) { return 0; }
void ReiPan_MenuMousePoll(void) {}
int ReiPan_HapticsMotors(unsigned char, unsigned char) { return 1; }
int ReiPan_PathResolveAsset(const char *, char *, int) { return 0; }
int ReiPan_ReplayPlaying(void) { return g_playback; }
void ReiPan_ReplayValue(int, void *, int) {}
void ReiPan_ReplayScriptPad(unsigned char *) {}
void ReiPan_ReplayLook(int, float look[2])
{
    if (g_playback && ReiPan_StepIsPartial()) look[0] = look[1] = 0.0f;
}
}

/* ---- the desk ---------------------------------------------------------- */

static int g_failed;

#define CHECK(condition)                                                       \
    do                                                                         \
    {                                                                          \
        if (!(condition) && g_failed++ < 20)                                   \
        {                                                                      \
            std::fprintf(stdout, "FAILED line %d  %s\n", __LINE__, #condition); \
        }                                                                      \
    } while (0)

static SDL_Joystick *g_stick;
static std::mt19937 g_dice(7);

static void Pad(SDL_GamepadButton button, bool down)
{
    SDL_SetJoystickVirtualButton(g_stick, button, down);
}

static void Mouse(Uint8 button, bool down)
{
    SDL_Event event;
    SDL_zero(event);
    event.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
    event.button.button = button;
    event.button.windowID = 1;
    ReiPan_GameMouseEvent(&event, 1);
}

static void Move(float x, float y)
{
    SDL_Event event;
    SDL_zero(event);
    event.type = SDL_EVENT_MOUSE_MOTION;
    event.motion.windowID = 1;
    event.motion.xrel = x;
    event.motion.yrel = y;
    ReiPan_GameMouseEvent(&event, 1);
}

static void Tick()
{
    ReiPan_StepBeginWhole();
    SDL_UpdateJoysticks();
    PadReadAll();
    ReiPan_GameMouseRequestLook();      /* what play does while it can look */
    ReiPan_GyroRequestAim();
}

template <typename F> static void Partial(float share, F look)
{
    PAD_WRK before[2];
    std::memcpy(before, pad_wrk, sizeof(before));
    ReiPan_StepBeginPartial(share);
    SDL_UpdateJoysticks();
    PadBeginPartial();
    CHECK(pad_wrk[0].trg == 0 && pad_wrk[0].rpt == 0 && pad_wrk[0].held == before[0].held);
    for (int i = 0; i < 16; i++)
    {
        CHECK(pad_wrk[0].cnt[i] != 1);          /* 1 reads as a press too */
    }
    look();
    pad_wrk[0].vib_big_time = 99;               /* a partial step's rumble */
    PadEndPartial();
    ReiPan_StepEndPartial();
    CHECK(std::memcmp(before, pad_wrk, sizeof(before)) == 0);
}

static void Partial(float share) { Partial(share, [] {}); }

/* ---- tests ------------------------------------------------------------- */

/* With nothing seen between ticks the latch is not there. */
static void LatchAlone()
{
    ReiPan_PressLatch latch;
    for (int i = 0; i < 100000; i++)
    {
        const unsigned int down = g_dice() & g_dice() & 0xffff;
        CHECK(latch.Tick(down) == down);
    }
}

/* Presses of any length at any moment, `pictures` looks a tick: how many the
 * game was told of. */
static void Taps(int pictures, bool all)
{
    const int kTickUs = 33333;
    int made = 0, told = 0, repeats = 0;
    int time = 0, next = 50000, up = 0;
    bool down = false;

    Pad(SDL_GAMEPAD_BUTTON_SOUTH, false);
    Tick();
    Tick();
    for (int i = 0; i < 6000; i++)
    {
        for (int p = 1; p <= pictures; p++)
        {
            const int now = time + kTickUs * p / pictures;
            /* Not under a picture long, or none could see it. */
            if (!down && now >= next)
            {
                down = true;
                made++;
                up = now + kTickUs / pictures + (int)(g_dice() % 60000);
                next = up + kTickUs / pictures + 34000 + (int)(g_dice() % 60000);
            }
            else if (down && now >= up)
            {
                down = false;
            }
            Pad(SDL_GAMEPAD_BUTTON_SOUTH, down);
            if (p < pictures)
            {
                Partial((float)p / (float)pictures);
            }
        }
        time += kTickUs;
        Tick();
        const bool pressed = (pad_wrk[0].trg & 0x40) != 0;
        told += pressed;
        repeats += pressed && (pad_wrk[0].old & 0x40) != 0;
    }
    std::fprintf(stdout, "%d pictures a tick: %d presses made, %d told\n", pictures, made, told);
    CHECK(repeats == 0);
    CHECK(!all || std::abs(made - told) <= 1);  /* one may be under way at the end */
    Pad(SDL_GAMEPAD_BUTTON_SOUTH, false);
    Tick();
    Tick();
}

/* Tap, and let go and press again, inside one tick. */
static void Between()
{
    const auto look = [](bool down) { Pad(SDL_GAMEPAD_BUTTON_SOUTH, down); Partial(0.5f); };
    look(true);
    look(false);
    Tick();
    CHECK((pad_wrk[0].trg & 0x40) != 0 && pad_wrk[0].press[6] == 255);
    Tick();
    CHECK((pad_wrk[0].held & 0x40) == 0);

    Pad(SDL_GAMEPAD_BUTTON_SOUTH, true);
    Tick();
    Tick();
    look(false);
    look(true);
    Tick();
    CHECK((pad_wrk[0].held & 0x40) == 0);
    Tick();
    CHECK((pad_wrk[0].trg & 0x40) != 0);
    Tick();
    CHECK((pad_wrk[0].held & 0x40) != 0 && pad_wrk[0].trg == 0);

    /* A press made while a menu has the controls is the menu's. */
    Pad(SDL_GAMEPAD_BUTTON_SOUTH, false);
    Tick();
    look(true);
    look(false);
    ReiPan_InputSetMenuSuppressed(1);
    Tick();
    ReiPan_InputSetMenuSuppressed(0);
    Tick();
    Tick();
    CHECK((pad_wrk[0].held & 0x40) == 0);
}

/* The stick now, the tick's own when a playback has nothing newer. */
static void Sticks()
{
    SDL_SetJoystickVirtualAxis(g_stick, SDL_GAMEPAD_AXIS_LEFTX, 0);
    Tick();
    SDL_SetJoystickVirtualAxis(g_stick, SDL_GAMEPAD_AXIS_LEFTX, 32767);
    Partial(0.25f, [] {
        CHECK(pad_wrk[0].analog[2] == 255);
        CHECK(pad_wrk[0].an_dir[0][0] != 0xff && pad_wrk[0].an_dir[1][0] == 0xff);
    });
    g_playback = true;
    Partial(0.25f, [] { CHECK(std::abs(pad_wrk[0].analog[2] - 127) <= 1); });
    g_playback = false;
    Tick();
    CHECK(pad_wrk[0].analog[2] == 255);
    SDL_SetJoystickVirtualAxis(g_stick, SDL_GAMEPAD_AXIS_LEFTX, 0);
    Tick();
}

/* Keys that push a stick: the walk at once, the slower aim by the part, and
 * where the next tick will have it at the end. */
static void Keys()
{
    bool *keys = const_cast<bool *>(SDL_GetKeyboardState(nullptr));
    Tick();
    keys[SDL_SCANCODE_D] = keys[SDL_SCANCODE_L] = true;
    Partial(0.0f, [] { CHECK(pad_wrk[0].analog[2] == 255 && std::abs(pad_wrk[0].analog[0] - 127) <= 1); });
    int half = 0, end = 0;
    Partial(0.5f, [&] { half = pad_wrk[0].analog[0]; });
    Partial(0.999f, [&] { end = pad_wrk[0].analog[0]; });
    Partial(0.5f, [&] { CHECK(pad_wrk[0].analog[0] == half); });    /* nothing kept */
    Tick();
    CHECK(half > 127 && half < end && std::abs(end - pad_wrk[0].analog[0]) <= 1);
    for (int i = 0; i < 6; i++)
    {
        Tick();
    }
    CHECK(pad_wrk[0].analog[0] == 255);
    keys[SDL_SCANCODE_D] = keys[SDL_SCANCODE_L] = false;
    for (int i = 0; i < 8; i++)
    {
        Tick();
    }
}

/* All of the travel reaches the ticks once, however often it is looked at. */
static void Looks()
{
    double moved = 0, told = 0;
    Move(1.0f, 0.0f);       /* the first event says which window to capture in */
    Tick();
    Tick();
    for (int i = 0; i < 5000; i++)
    {
        double since = 0;
        const int pictures = 1 + (int)(g_dice() % 5);
        for (int p = 0; p < pictures; p++)
        {
            const float x = (float)((int)(g_dice() % 41) - 20);
            Move(x, 0.0f);
            since += x * 0.0035;
            Partial(0.5f, [&] {
                float yaw = 0;
                ReiPan_GameMouseLook(&yaw, nullptr);
                CHECK(std::fabs(yaw - since) < 1.0e-4);
                ReiPan_GameMouseLook(&yaw, nullptr);
                CHECK(std::fabs(yaw - since) < 1.0e-4);
                g_playback = true;
                CHECK(ReiPan_GameMouseLook(&yaw, nullptr) == 0);
                g_playback = false;
            });
        }
        moved += since;
        Tick();
        float yaw = 0;
        ReiPan_GameMouseLook(&yaw, nullptr);
        CHECK(std::fabs(yaw - since) < 1.0e-4);
        told += yaw;
    }
    CHECK(std::fabs(moved - told) < 0.01);
}

/* The same of the gyro, turning at about a radian a second. */
static void Gyro()
{
    Uint64 at = 1000000000;
    double turned = 0, told = 0;
    const auto sample = [&](double *since) {
        SDL_Event event;
        SDL_zero(event);
        event.type = SDL_EVENT_GAMEPAD_SENSOR_UPDATE;
        event.gsensor.which = SDL_GetJoystickID(g_stick);
        event.gsensor.sensor = SDL_SENSOR_GYRO;
        event.gsensor.data[1] = 0.5f + (float)(g_dice() % 1000) / 1000.0f;
        at += 4000000;
        event.gsensor.sensor_timestamp = at;
        ReiPan_GyroEvent(&event);
        *since -= event.gsensor.data[1] * 0.004;
    };
    ReiPan_GyroSettings set;
    ReiPan_GyroGetSettings(&set);
    set.sensitivity = 1.0f;
    ReiPan_GyroSetSettings(&set);
    double none = 0;
    sample(&none);
    Tick();
    Tick();
    for (int i = 0; i < 2000; i++)
    {
        double since = 0;
        for (int p = 0; p < 4; p++)
        {
            sample(&since);
            Partial(0.5f, [&] {
                float yaw = 0;
                ReiPan_GyroLook(&yaw, nullptr);
                CHECK(std::fabs(yaw - since) < 1.0e-4);
            });
        }
        turned += since;
        Tick();
        float yaw = 0;
        ReiPan_GyroLook(&yaw, nullptr);
        told += yaw;
    }
    CHECK(turned < -10.0 && std::fabs(turned - told) < 0.01);
}

/* The mouse's shutter: every click fires, one shorter than a tick too. */
static void Shutter()
{
    static GPHASE_NODE play(nullptr, 32);
    GetGPhaseCtrl()->leaf = &play;
    ingame_wrk.plyr_wrk = &g_rei;
    g_rei.flags |= PLYR_FLG_800000;
    pad_key[PAD_KEY_06] = 0x80;
    const auto fired = [] { return (pad_wrk[0].trg & 0x80) != 0; };
    const auto held = [] { return (pad_wrk[0].held & 0x80) != 0; };

    Tick();
    Mouse(SDL_BUTTON_LEFT, true);
    Mouse(SDL_BUTTON_LEFT, false);
    Tick();
    CHECK(fired());
    Tick();
    CHECK(!held());

    Mouse(SDL_BUTTON_LEFT, true);
    Tick();
    CHECK(fired());
    Tick();
    CHECK(held() && !fired());
    Mouse(SDL_BUTTON_LEFT, false);
    Mouse(SDL_BUTTON_LEFT, true);
    Tick();
    CHECK(!held());
    Tick();
    CHECK(fired());
    Partial(0.5f);
    Mouse(SDL_BUTTON_LEFT, false);
    Tick();
    CHECK(!held());
    ingame_wrk.plyr_wrk = nullptr;
    Tick();
}

int main(int, char **)
{
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    SDL_Init(SDL_INIT_JOYSTICK | SDL_INIT_GAMEPAD);
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    const SDL_VirtualJoystickSensorDesc gyro = {SDL_SENSOR_GYRO, 250.0f};
    desc.nsensors = 1;
    desc.sensors = &gyro;
    desc.SetSensorsEnabled = [](void *, bool) { return true; };
    const SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
    g_stick = SDL_OpenJoystick(id);
    char guid[REIPAN_GAMEPAD_GUID_LEN];
    SDL_GUIDToString(SDL_GetGamepadGUIDForID(id), guid, sizeof(guid));
    ReiPan_InputSetPreferredGamepad(guid);      /* not one that is plugged in */
    if (g_stick == nullptr)
    {
        std::fprintf(stdout, "no virtual gamepad: %s\n", SDL_GetError());
        return 1;
    }
    /* Triggers rest at the bottom. */
    SDL_SetJoystickVirtualAxis(g_stick, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, -32768);
    SDL_SetJoystickVirtualAxis(g_stick, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, -32768);

    PadOpenAll();
    for (int i = 0; i < 20; i++)
    {
        Tick();
    }
    CHECK(pad_wrk[0].step == PAD_STEP_READY && pad_wrk[0].id == 0x79 && pad_wrk[0].held == 0);

    LatchAlone();
    Taps(1, false);
    Taps(2, true);
    Taps(4, true);
    Taps(8, true);
    Between();
    Sticks();
    Keys();
    Looks();
    Gyro();
    Shutter();
    std::fprintf(stdout, g_failed ? "%d checks FAILED\n" : "all checks passed\n", g_failed);
    return g_failed != 0;
}
