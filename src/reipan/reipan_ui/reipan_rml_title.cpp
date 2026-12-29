#include "reipan_rml_title.h"
#include "reipan_rml_common.h"
#include "reipan_rmlui.h"
#include "../replay/reipan_replay.h"

#include <RmlUi/Core.h>

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_log.h>

#include <string>
#include <vector>

namespace
{
constexpr const char *kDocumentPath = "resources/rml/title.rml";

/* The port's own entry, which the game has no number for. */
constexpr int kEntryExit = -1;

struct Entry
{
    int csr;
    const char *label;
};

/* In the game's order and with its numbers (title_menu.c, cursor 0x11).  Its
 * fifth entry, Video, picked between 50 Hz, 60 Hz and 480p: the port's video
 * settings are in Options, so it is left out. */
constexpr Entry kMenuEntries[] = {
    {0, "New Game"}, {1, "Load Game"},       {2, "Album"},
    {3, "Options"},  {kEntryExit, "Exit Game"},
};

/* Cursor 0x33's. */
constexpr Entry kDifficultyEntries[] = {
    {0, "Easy"}, {1, "Normal"}, {2, "Hard"}, {3, "Nightmare"},
};

enum Mode
{
    MODE_PRESS,
    MODE_MENU,
    MODE_DIFFICULTY,
    MODE_COUNT,
    MODE_NONE = MODE_COUNT,
};

constexpr const char *kScreenIds[MODE_COUNT] = {"press", "menu", "difficulty"};

class Listener final : public Rml::EventListener
{
public:
    void ProcessEvent(Rml::Event &event) override;
};

struct TitleState
{
    Rml::ElementDocument *document = nullptr;
    Rml::Element *screens[MODE_COUNT] = {};
    Rml::Element *press_text = nullptr;
    Rml::Element *prompts = nullptr;
    std::string shown_prompts;
    std::string shown_press;

    /* The list on show, and the cursor in it. */
    std::vector<int> entries;
    std::vector<Rml::Element *> rows;
    int cursor = 0;

    Mode mode = MODE_NONE;
    bool visible = false;
    /* Asked for since the last Frame(). */
    bool requested = false;
    int command = REIPAN_RML_TITLE_NONE;
    ReiPanRmlCommon::ConfirmDialog confirm;
};

TitleState g_title;
Listener g_listener;

void Select(int index)
{
    g_title.cursor = index;
    for (size_t i = 0; i < g_title.rows.size(); i++)
    {
        g_title.rows[i]->SetClass("selected", (int)i == index);
    }
}

int IndexOf(int csr)
{
    for (size_t i = 0; i < g_title.entries.size(); i++)
    {
        if (g_title.entries[i] == csr)
        {
            return (int)i;
        }
    }
    return -1;
}

/* Fills the list of `mode` with the entries whose bit is in `open` -- Exit
 * Game always -- and puts the cursor on `csr`. */
template <size_t N>
void BuildList(Mode mode, const Entry (&entries)[N], unsigned int open, int csr)
{
    const std::string screen = kScreenIds[mode];
    std::string rml;

    g_title.entries.clear();
    g_title.rows.clear();
    for (const Entry &entry : entries)
    {
        if (entry.csr != kEntryExit && (open & (1u << entry.csr)) == 0)
        {
            continue;
        }
        rml += "<div id=\"" + screen + "-" +
               std::to_string(g_title.entries.size()) +
               "\" class=\"entry selectable\">";
        rml += ReiPanRmlCommon::Escape(entry.label);
        rml += "</div>";
        g_title.entries.push_back(entry.csr);
    }
    g_title.document->GetElementById(screen + "-items")->SetInnerRML(rml);
    for (size_t i = 0; i < g_title.entries.size(); i++)
    {
        g_title.rows.push_back(
            g_title.document->GetElementById(screen + "-" + std::to_string(i)));
    }
    const int start = IndexOf(csr);
    Select(start >= 0 ? start : 0);
}

void Queue(int command)
{
    g_title.command = command;
}

/* As the window's close button: the renderer's event pump ends the process. */
void Quit()
{
    SDL_Event quit{};
    quit.type = SDL_EVENT_QUIT;
    SDL_PushEvent(&quit);
}

void Choose(int index)
{
    if (index < 0 || index >= (int)g_title.entries.size())
    {
        return;
    }
    Select(index);
    if (g_title.entries[index] == kEntryExit)
    {
        ReiPanRmlCommon::PlayDecide();
        g_title.confirm.Open("Exit the game?", "", Quit);
        return;
    }
    /* The phase plays the decide cue as it moves on. */
    Queue(REIPAN_RML_TITLE_CHOOSE);
}

/* The cursor goes round. */
void Move(int direction)
{
    const int count = (int)g_title.entries.size();
    if (count == 0)
    {
        return;
    }
    Select((g_title.cursor + direction + count) % count);
    ReiPanRmlCommon::PlayCursor();
}

void HandleKey(Rml::Event &event)
{
    const int key =
        event.GetParameter<int>("key_identifier", Rml::Input::KI_UNKNOWN);
    if (g_title.mode == MODE_PRESS)
    {
        /* START or Cross, as the game asks; they arrive as Escape and Enter. */
        switch (key)
        {
        case Rml::Input::KI_RETURN:
        case Rml::Input::KI_NUMPADENTER:
        case Rml::Input::KI_SPACE:
        case Rml::Input::KI_ESCAPE:
            Queue(REIPAN_RML_TITLE_START);
            event.StopPropagation();
            break;
        default:
            break;
        }
        return;
    }

    if (g_title.confirm.HandleKey(key))
    {
        event.StopPropagation();
        return;
    }
    switch (key)
    {
    case Rml::Input::KI_UP: Move(-1); break;
    case Rml::Input::KI_DOWN: Move(1); break;
    case Rml::Input::KI_RETURN:
    case Rml::Input::KI_NUMPADENTER:
    case Rml::Input::KI_SPACE: Choose(g_title.cursor); break;
    /* The phase plays the cancel cue as it goes back. */
    case Rml::Input::KI_ESCAPE: Queue(REIPAN_RML_TITLE_BACK); break;
    default: return;
    }
    event.StopPropagation();
}

int RowAt(Rml::Element *element)
{
    for (; element != nullptr; element = element->GetParentNode())
    {
        for (size_t i = 0; i < g_title.rows.size(); i++)
        {
            if (element == g_title.rows[i])
            {
                return (int)i;
            }
        }
    }
    return -1;
}

bool InPrompt(Rml::Element *element, const char *id)
{
    for (; element != nullptr; element = element->GetParentNode())
    {
        if (element->GetId() == id)
        {
            return true;
        }
    }
    return false;
}

void Listener::ProcessEvent(Rml::Event &event)
{
    /* Nothing more until the phase has taken the last answer. */
    if (!g_title.visible || g_title.command != REIPAN_RML_TITLE_NONE)
    {
        return;
    }
    if (event == Rml::EventId::Keydown)
    {
        HandleKey(event);
        return;
    }
    if (g_title.mode == MODE_PRESS)
    {
        /* A click anywhere is the press the screen asks for. */
        if (event == Rml::EventId::Click)
        {
            Queue(REIPAN_RML_TITLE_START);
        }
        return;
    }
    if (g_title.confirm.IsOpen())
    {
        return;
    }

    Rml::Element *target = event.GetTargetElement();
    const int row = RowAt(target);
    if (event == Rml::EventId::Mouseover)
    {
        if (ReiPanRml::PointerActive() && row >= 0 && row != g_title.cursor)
        {
            Select(row);
            ReiPanRmlCommon::PlayCursor();
        }
    }
    else if (event == Rml::EventId::Click)
    {
        if (row >= 0)
        {
            Choose(row);
        }
        else if (InPrompt(target, "prompt-back"))
        {
            Queue(REIPAN_RML_TITLE_BACK);
        }
    }
}

/* What to press, on whichever the player last used. */
void RefreshPress()
{
    std::string text = "Press ";
    text += ReiPanRml::UsingPad()
                ? ReiPanRml::PadButtonName(SDL_GAMEPAD_BUTTON_START)
                : "Enter";
    if (text != g_title.shown_press)
    {
        g_title.press_text->SetInnerRML(ReiPanRmlCommon::Escape(text));
        g_title.shown_press = text;
    }
}

void RefreshPrompts()
{
    static const ReiPanRmlCommon::Prompt kPrompts[] = {
        {"Enter", SDL_GAMEPAD_BUTTON_SOUTH, "Select", nullptr},
        {"Esc", SDL_GAMEPAD_BUTTON_NORTH, "Back", "prompt-back"},
    };
    const std::string prompts = g_title.mode != MODE_PRESS
                                    ? ReiPanRmlCommon::PromptsRml(kPrompts, 2)
                                    : std::string();
    if (prompts != g_title.shown_prompts)
    {
        g_title.prompts->SetInnerRML(prompts);
        g_title.shown_prompts = prompts;
    }
}

void ShowScreen(Mode mode)
{
    for (int i = 0; i < MODE_COUNT; i++)
    {
        g_title.screens[i]->SetClass("shown", i == mode);
    }
}

/* Up for this frame, in `mode`. */
int Show(Mode mode, int csr, unsigned int open)
{
    if (g_title.document == nullptr)
    {
        return 0;
    }
    g_title.requested = true;
    if (g_title.visible && g_title.mode == mode)
    {
        return 1;
    }

    g_title.mode = mode;
    g_title.command = REIPAN_RML_TITLE_NONE;
    g_title.confirm.Close();
    if (mode == MODE_MENU)
    {
        BuildList(mode, kMenuEntries, open, csr);
    }
    else if (mode == MODE_DIFFICULTY)
    {
        BuildList(mode, kDifficultyEntries, open, csr);
    }
    ShowScreen(mode);
    if (!g_title.visible)
    {
        g_title.document->Show(Rml::ModalFlag::Modal, Rml::FocusFlag::Document);
        g_title.visible = true;
    }
    RefreshPress();
    RefreshPrompts();
    return 1;
}
}

namespace ReiPanRmlTitle
{
bool Init(Rml::Context *context)
{
    if (context == nullptr)
    {
        return false;
    }
    Rml::ElementDocument *document = context->LoadDocument(kDocumentPath);
    if (document == nullptr)
    {
        SDL_Log("ReiPan RmlUi: could not load %s", kDocumentPath);
        return false;
    }
    bool complete = document->GetElementById("menu-items") != nullptr &&
                    document->GetElementById("difficulty-items") != nullptr;
    for (int i = 0; i < MODE_COUNT; i++)
    {
        g_title.screens[i] = document->GetElementById(kScreenIds[i]);
        complete = complete && g_title.screens[i] != nullptr;
    }
    g_title.press_text = document->GetElementById("press-text");
    g_title.prompts = document->GetElementById("prompts");
    if (!complete || g_title.press_text == nullptr || g_title.prompts == nullptr)
    {
        SDL_Log("ReiPan RmlUi: %s is missing its elements", kDocumentPath);
        document->Close();
        g_title = TitleState();
        return false;
    }
    g_title.document = document;
    g_title.confirm.Attach(document, "confirm");
    for (Rml::EventId id : {Rml::EventId::Keydown, Rml::EventId::Click,
                            Rml::EventId::Mouseover})
    {
        document->AddEventListener(id, &g_listener);
    }
    return true;
}

void Shutdown()
{
    g_title.confirm.Detach();
    g_title = TitleState();
}

void Frame()
{
    if (g_title.visible && !g_title.requested)
    {
        g_title.confirm.Close();
        ShowScreen(MODE_NONE);
        g_title.document->Hide();
        g_title.visible = false;
        g_title.mode = MODE_NONE;
        g_title.command = REIPAN_RML_TITLE_NONE;
    }
    g_title.requested = false;
    if (g_title.visible)
    {
        RefreshPress();
        RefreshPrompts();
    }
}
}

extern "C" {

int ReiPan_RmlTitleIsAvailable(void)
{
    return g_title.document != nullptr ? 1 : 0;
}

int ReiPan_RmlTitleShowPress(void)
{
    return Show(MODE_PRESS, 0, 0);
}

int ReiPan_RmlTitleShowMenu(int csr)
{
    return Show(MODE_MENU, csr, ~0u);
}

int ReiPan_RmlTitleShowDifficulty(int csr, unsigned int open)
{
    return Show(MODE_DIFFICULTY, csr, open);
}

void ReiPan_RmlTitleKeep(void)
{
    g_title.requested = true;
}

int ReiPan_RmlTitleConsumeCommand(void)
{
    int command = g_title.command;
    g_title.command = REIPAN_RML_TITLE_NONE;
    ReiPan_ReplayValue(REIPAN_REPLAY_UI, &command, sizeof(command));
    return command;
}

int ReiPan_RmlTitleGetCursor(void)
{
    int entry = g_title.cursor < 0 || g_title.cursor >= (int)g_title.entries.size()
                    ? -1 : (int)g_title.entries[g_title.cursor];
    ReiPan_ReplayValue(REIPAN_REPLAY_UI, &entry, sizeof(entry));
    return entry;
}

void ReiPan_RmlTitleSetCursor(int csr)
{
    const int index = IndexOf(csr);
    if (index >= 0 && index != g_title.cursor)
    {
        Select(index);
    }
}
}
