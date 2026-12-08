#ifndef REIPAN_UNDUB_H
#define REIPAN_UNDUB_H

#include <stddef.h>
#include <stdint.h>

#include "reipan_file.h"

#ifdef __cplusplus
#include <string>

extern "C" {
#endif

/*
 * The undub: the Japanese voices, sound banks and movies, played from the
 * player's own copy of the Japanese release, Zero: Shisei no Koe (SLPS-25544),
 * in place of this release's.  Options > Special turns it on and picks the disc
 * (reipan_rml_options.cpp); [undub] in reipan.ini keeps both.
 *
 * What is swapped, measured against the European disc (SLES-53825), file by
 * file of the two ZERO3.FHD tables, which name the same files:
 *
 *   * every stream under bin/data/adpcm/ (316 .hxd / .str pairs, 238 of them
 *     different) -- the voices of the events, the ghosts, the NPCs, the
 *     telephone, the radio, the tapes and the engine scenes, and the music and
 *     ambience that differ, the title's among them;
 *   * every sound bank under bin/data/se/ (209 .hxd / .bd pairs) -- the 50
 *     that differ hold Rei's, Miku's, Kei's and the ghosts' calls and battle
 *     cries.  Each has the same number of sounds in both releases, so a sound
 *     number means the same sound;
 *   * every movie, bin/data/movie/*.pss (57, 35 of them different).  All of
 *     them run as long as this release's but three endings that are longer in
 *     Japanese, so the caption tables, which count film frames and are in the
 *     executable, still fit (none of the longer three has a caption where it
 *     differs);
 *   * scene.vol, the volume of each scene's soundtrack (six differ), and the
 *     scenes' .eff files (only scene9900.eff differs: its effects are timed to
 *     the longer Japanese film).
 *
 * The rest is this release's: the text, the event scripts, the caption tables.
 * The voice captions (subtitle.obj) are kept and timed to the Japanese
 * recording each one runs with (ReiPan_Undub_RetimeCaptions): the Japanese
 * disc has captions for almost none of them.  No line goes unheard here that
 * the Japanese release speaks: every voice its event scripts start, this
 * release's start too, through its caption requests; and no voice of this
 * release is silent where the Japanese one speaks.
 *
 * How.  The redirection is in the file table: cddat.c asks
 * ReiPan_Undub_GetFile() for each file, and a swapped one answers with the
 * Japanese size, storage and a start sector past this release's archive,
 * REIPAN_UNDUB_SECTOR_BASE plus its sector on the Japanese disc.  Every reader
 * of the archive -- the IOP's sector reads (sound streams), the file loader
 * (banks, scene.vol) and the movie stream -- hands such a sector here.  So the
 * sizes the game allocates, streams and plays by are the Japanese files' own,
 * whatever their length, and a file and the header that describes it always
 * come from the same disc.
 *
 * It is decided once, as the file table loads: a change applies on the next
 * start, and nothing about it moves while the game runs.
 */

/* Sector N of the Japanese IMG_BD.BIN is REIPAN_UNDUB_SECTOR_BASE + N.  Past
 * the end of this release's archive (1.22 million sectors), and the Japanese
 * one's 1.32 million fit below the sectors libcdvd hands out to the files it
 * maps (0x71000000). */
#define REIPAN_UNDUB_SECTOR_BASE 0x00200000u

/* A file of this release played from the Japanese disc. */
typedef struct
{
    uint32_t start_sector;  /* REIPAN_UNDUB_SECTOR_BASE + its sector there */
    uint32_t size;          /* unpacked size (ZERO3.FHD's size table) */
    uint32_t stored;        /* stored size */
    uint32_t compressed;    /* 1 when stored compressed */
    uint32_t local_size;    /* this release's own unpacked size */
} ReiPan_UndubFile;

/* cddat.c, once this release's ZERO3.FHD (`fhd`, `size` bytes) is latched:
 * reads [undub] and, when it is on, the Japanese disc's table, and decides
 * what is swapped.  Only the first call does anything. */
void ReiPan_Undub_Bind(const void *fhd, size_t size);
/* The game's own data is the Japanese release: there is nothing to undub. */
void ReiPan_Undub_SetBaseIsJapanese(void);

/* Whether this run plays the Japanese files. */
int ReiPan_Undub_IsActive(void);

/* The Japanese file standing in for file `file_no`, or NULL. */
const ReiPan_UndubFile *ReiPan_Undub_GetFile(int file_no);

/* Is `sector` one of the Japanese archive's? */
int ReiPan_Undub_IsJapaneseSector(uint32_t sector);

/* `size` bytes from the start of `sector`: -1 when that is not one of the
 * Japanese archive's sectors (read this release's), else 1.  Never a failure:
 * past the end of the Japanese archive, or when the disc cannot be read, the
 * bytes are zeroes -- a voice that falls silent rather than the IOP retrying a
 * read for ever. */
int ReiPan_Undub_Read(uint32_t sector, void *buf, size_t size);

/* The movie stream: the Japanese archive opened for reading, with *offset set
 * to where `sector` is in what is returned.  NULL when it cannot be opened. */
ReiPan_File *ReiPan_Undub_OpenArchive(uint32_t sector, int64_t *offset);

/* subtitle.c, once the caption table (`size` bytes at `data`) has loaded: each
 * caption's lines timed to the Japanese recording it runs with, from the
 * speech of both recordings (reipan_undub_captions.inc, made by
 * tools/undub_captions.py), else scaled to its length.  Does nothing while the
 * undub is off. */
void ReiPan_Undub_RetimeCaptions(void *data, size_t size);

/* The options screen's file dialog for the Japanese disc: an image (.iso), or
 * IMG_BD.BIN of a folder holding the disc's files.  The choice is checked, and
 * saved with the undub switched on, by ReiPan_Undub_ServiceBrowser() on the
 * game thread. */
void ReiPan_Undub_BrowseForDisc(void);
void ReiPan_Undub_ServiceBrowser(void);
/* Whether the dialog is up. */
int ReiPan_Undub_IsBrowsing(void);

#ifdef __cplusplus
}

/* The options screen. */

/* What the undub does this run, or why it cannot, in words for the player;
 * empty when it is off and nothing is wrong. */
std::string ReiPan_Undub_GetStatus();
/* Whether the settings differ from what this run started with. */
bool ReiPan_Undub_IsRestartPending();
#endif

#endif /* REIPAN_UNDUB_H */
