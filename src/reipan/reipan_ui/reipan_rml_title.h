#ifndef REIPAN_RML_TITLE_H
#define REIPAN_RML_TITLE_H

/*
 * The title screen, in RmlUi: Press START, the menu as one column -- New Game,
 * Load Game, Album, Options and, the port's own, Exit Game -- and the
 * difficulty select New Game leads to.
 *
 * Stands in for the text TITLE_PHF draws over the logo (one entry at a time
 * between two arrows).  The game still owns the phases (outgame/title_menu.c):
 * each frame it wants a screen it asks for it, and it acts on what the player
 * chose with its own code -- the phase changes, the cues -- exactly as on its
 * own input.  A frame that does not ask hides it, so the screen goes with the
 * phase.  Exit Game alone is answered here: it closes the port as the window's
 * close button does, after a yes / no.
 */

/* What the player did, for the phase to act on. */
#define REIPAN_RML_TITLE_NONE   0
#define REIPAN_RML_TITLE_START  1   /* Press START answered                  */
#define REIPAN_RML_TITLE_BACK   2   /* backed out to the screen before       */
#define REIPAN_RML_TITLE_CHOOSE 3   /* an entry: ReiPan_RmlTitleGetCursor()  */

#ifdef __cplusplus
extern "C" {
#endif

/* 1 when the screen can come up; 0 when RmlUi is unavailable and the game
 * should draw and read its own.  Does not change while the game runs. */
int  ReiPan_RmlTitleIsAvailable(void);

/* Put a screen up for this frame.  `csr` is where the cursor starts when the
 * screen opens: a title menu item (0 new game .. 3 option) or a difficulty,
 * of which `open` has a bit for each one that can be chosen.  1 when it is
 * up, 0 as above. */
int  ReiPan_RmlTitleShowPress(void);
int  ReiPan_RmlTitleShowMenu(int csr);
int  ReiPan_RmlTitleShowDifficulty(int csr, unsigned int open);
/* Leave whatever is up there for this frame too, across a phase change. */
void ReiPan_RmlTitleKeep(void);

int  ReiPan_RmlTitleConsumeCommand(void);
/* The cursor in the game's own numbers, -1 on an entry the game has not
 * (Exit Game).  Setting it to an entry that is not listed does nothing. */
int  ReiPan_RmlTitleGetCursor(void);
void ReiPan_RmlTitleSetCursor(int csr);

#ifdef __cplusplus
}

namespace Rml
{
class Context;
}

namespace ReiPanRmlTitle
{
bool Init(Rml::Context *context);
void Shutdown();
void Frame();
}
#endif

#endif
