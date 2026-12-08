/* ==========================================================================
 *  reipan_undub.cpp  --  the Japanese voices, banks and movies
 *
 *  See reipan_undub.h for what is swapped and how.
 *
 *  Threads.  Everything here is decided by ReiPan_Undub_Bind(), on the game
 *  thread while the file table loads, before any file is read through it, and
 *  never changes after: the IOP's stream reads, the loader thread and the
 *  movie stream only ever read g_state.  The file dialog answers on a thread of
 *  its own and hands its choice over under g_pick's mutex.
 * ======================================================================== */

#include "reipan_undub.h"

#include "reipan_file.h"
#include "reipan_iso9660.h"
#include "../os/reipan_host.h"
#include "../reipan_config.h"
#include "../reipan_ui/reipan_rmlui.h"
#include "system/eeiop/cddat.h"     // CDDAT_HEADER, CdDatIsJapaneseTable

#include <SDL3/SDL_dialog.h>
#include <SDL3/SDL_error.h>
#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_log.h>
#include <SDL3/SDL_stdinc.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace
{

constexpr uint64_t kSector = 0x800;
constexpr uint32_t kNoFile = 0xffffffffu;

/* The sectors libcdvd hands out to the files it maps one by one
 * (REIPAN_CD_FILE_LSN_BASE): the Japanese archive has to end below them. */
constexpr uint64_t kMappedFileSector = 0x71000000u;

/* The largest ZERO3.FHD worth reading: the Japanese disc's is 270 KB. */
constexpr uint64_t kFileTableMax = 16u << 20;

constexpr const char *kNotJapanese =
    "That is not the Japanese release, Zero: Shisei no Koe (SLPS-25544). Choose "
    "an image of your Japanese disc, or IMG_BD.BIN copied from it.";
constexpr const char *kIncomplete =
    "That copy of the Japanese disc is cut short. Copy or dump it again.";
constexpr const char *kUnreadable =
    "The Japanese disc could not be read. Check that it is still there.";

/* ---------------------------------------------------------------------------
 *  The tables
 * ------------------------------------------------------------------------ */

std::string Lower(std::string s)
{
    for (char &c : s)
    {
        c = (char)std::tolower((unsigned char)c);
    }
    return s;
}

bool EndsWith(const std::string &s, const char *tail)
{
    const size_t n = std::strlen(tail);
    return s.size() >= n && s.compare(s.size() - n, n, tail) == 0;
}

uint32_t Word(const std::vector<uint8_t> &bytes, uint64_t offset)
{
    uint32_t value = 0;
    if (offset + 4 <= bytes.size())
    {
        std::memcpy(&value, bytes.data() + offset, 4);
    }
    return value;
}

/* One entry of a ZERO3.FHD, as fhd.py and cddat.h read it. */
struct FhdEntry
{
    std::string path;       /* folder + name, lower case */
    uint32_t size = kNoFile;
    uint32_t stored = 0;
    uint32_t compressed = 0;
    uint32_t sector = 0;
};

/* Every entry of the table in `bytes`; empty when it is not a file table. */
std::vector<FhdEntry> ParseFhd(const std::vector<uint8_t> &bytes)
{
    std::vector<FhdEntry> entries;
    CDDAT_HEADER header;
    if (bytes.size() < sizeof(header))
    {
        return entries;
    }
    std::memcpy(&header, bytes.data(), sizeof(header));
    if (header.magic != CDDAT_FHD_MAGIC || header.file_num <= 0)
    {
        return entries;
    }

    const uint64_t count = (uint64_t)header.file_num;
    if ((uint64_t)header.size_tbl + count * 4 > bytes.size() ||
        (uint64_t)header.cmp_tbl + count * 4 > bytes.size() ||
        (uint64_t)header.lba_tbl + count * 4 > bytes.size() ||
        (uint64_t)header.name_tbl + count * 8 > bytes.size())
    {
        return entries;
    }

    auto text = [&bytes](uint32_t offset) {
        std::string s;
        for (uint64_t i = offset; i < bytes.size() && bytes[i] != 0 && s.size() < 256; i++)
        {
            s += (char)bytes[i];
        }
        return s;
    };

    entries.resize((size_t)count);
    for (uint64_t i = 0; i < count; i++)
    {
        FhdEntry &e = entries[(size_t)i];
        e.path = Lower(text(Word(bytes, header.name_tbl + i * 8)) +
                       text(Word(bytes, header.name_tbl + i * 8 + 4)));
        e.size = Word(bytes, header.size_tbl + i * 4);
        const uint32_t cmp = Word(bytes, header.cmp_tbl + i * 4);
        e.stored = cmp >> 1;
        e.compressed = cmp & 1;
        e.sector = Word(bytes, header.lba_tbl + i * 4);
    }
    return entries;
}

/* What is swapped, by this release's path ("../bin/data/adpcm/x.str"). */
enum class Kind
{
    None,
    Stream,     /* adpcm/: .hxd and .str */
    Bank,       /* se/: .hxd and .bd */
    Movie,      /* movie/*.pss */
    SceneData,  /* scene.vol, scene/*.eff */
};

Kind KindOf(const std::string &path)
{
    if (path.find("/adpcm/") != std::string::npos)
    {
        return Kind::Stream;
    }
    if (path.find("/se/") != std::string::npos)
    {
        return Kind::Bank;
    }
    if (path.find("/movie/") != std::string::npos && EndsWith(path, ".pss"))
    {
        return Kind::Movie;
    }
    if (path.find("/scene/") != std::string::npos &&
        (EndsWith(path, "/scene.vol") || EndsWith(path, ".eff")))
    {
        return Kind::SceneData;
    }
    return Kind::None;
}

/* ---------------------------------------------------------------------------
 *  The Japanese disc
 * ------------------------------------------------------------------------ */

/* Its IMG_BD.BIN: `size` bytes at `base` in the host file `path` -- a disc
 * image, or the archive itself. */
struct Archive
{
    std::string path;
    uint64_t base = 0;
    uint64_t size = 0;
};

std::string ForwardSlashes(std::string path)
{
    std::replace(path.begin(), path.end(), '\\', '/');
    return path;
}

std::string ParentOf(const std::string &path)
{
    const size_t slash = path.find_last_of('/');
    return slash == std::string::npos ? std::string() : path.substr(0, slash + 1);
}

std::string BaseName(const std::string &path)
{
    const size_t slash = path.find_last_of('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

bool IsDirectory(const std::string &path)
{
    SDL_PathInfo info;
    return SDL_GetPathInfo(path.c_str(), &info) && info.type == SDL_PATHTYPE_DIRECTORY;
}

/* `name` in `folder` as a host file, with or without the ";1" a disc copied
 * file by file keeps; empty when neither is there. */
std::string FileIn(const std::string &folder, const char *name)
{
    for (const std::string &candidate :
         {folder + name, folder + name + ";1", folder + Lower(name)})
    {
        if (ReiPan_FileSize(candidate.c_str()) >= 0)
        {
            return candidate;
        }
    }
    return std::string();
}

/* IMG_BD.BIN or ZERO3.FHD, which stand for the folder holding them both. */
bool IsDiscFileName(const std::string &name)
{
    const std::string lower = Lower(name);
    return lower == "img_bd.bin" || lower == "img_bd.bin;1" || lower == "zero3.fhd" ||
           lower == "zero3.fhd;1";
}

/* Open the Japanese disc at `where` -- an image, IMG_BD.BIN, or the folder
 * holding it -- and check that it is the Japanese release, whole.  `table`
 * gets its file table. */
bool OpenDisc(const std::string &where, Archive *archive,
              std::vector<FhdEntry> *table, std::string *problem)
{
    std::string path = ForwardSlashes(where);
    while (path.size() > 1 && path.back() == '/')
    {
        path.pop_back();
    }

    std::vector<uint8_t> fhd;
    const bool folder = IsDirectory(path);

    if (folder || IsDiscFileName(BaseName(path)))
    {
        const std::string dir = folder ? path + "/" : ParentOf(path);
        archive->path = FileIn(dir, "IMG_BD.BIN");
        const std::string fhd_path = FileIn(dir, "ZERO3.FHD");
        if (archive->path.empty() || fhd_path.empty())
        {
            *problem = "IMG_BD.BIN and ZERO3.FHD of the Japanese disc have to be in "
                       "the same folder.";
            return false;
        }
        const int64_t archive_size = ReiPan_FileSize(archive->path.c_str());
        const int64_t fhd_size = ReiPan_FileSize(fhd_path.c_str());
        if (archive_size <= 0 || fhd_size <= 0 || (uint64_t)fhd_size > kFileTableMax)
        {
            *problem = fhd_size > 0 ? kNotJapanese : kUnreadable;
            return false;
        }
        archive->base = 0;
        archive->size = (uint64_t)archive_size;
        fhd.resize((size_t)fhd_size);
        if (!ReiPan_FileReadAt(fhd_path.c_str(), 0, fhd.data(), fhd.size()))
        {
            *problem = kUnreadable;
            return false;
        }
    }
    else
    {
        ReiPanIso9660::Image image;
        switch (image.Open(path))
        {
        case ReiPanIso9660::OpenResult::Ok:
            break;
        case ReiPanIso9660::OpenResult::NotAnImage:
            *problem = "That file is not a disc image ReiPan can read. Choose an "
                       ".iso (a .chd or .cso has to be turned back into an .iso "
                       "first) or IMG_BD.BIN.";
            return false;
        default:
            *problem = kUnreadable;
            return false;
        }

        ReiPanIso9660::Entry bd;
        ReiPanIso9660::Entry table_entry;
        if (!image.Find("IMG_BD.BIN", bd) || bd.directory ||
            !image.Find("ZERO3.FHD", table_entry) || table_entry.directory)
        {
            *problem = kNotJapanese;
            return false;
        }
        if (bd.offset > image.Size() || bd.size > image.Size() - bd.offset ||
            table_entry.offset > image.Size() ||
            table_entry.size > image.Size() - table_entry.offset)
        {
            *problem = kIncomplete;
            return false;
        }
        if (table_entry.size > kFileTableMax)
        {
            *problem = kNotJapanese;
            return false;
        }
        archive->path = path;
        archive->base = bd.offset;
        archive->size = bd.size;
        fhd.resize((size_t)table_entry.size);
        if (!image.Read(table_entry.offset, fhd.data(), fhd.size()))
        {
            *problem = kUnreadable;
            return false;
        }
    }

    /* The retail table, byte for byte: what the swap list was measured on. */
    if (!CdDatIsJapaneseTable(fhd.data(), fhd.size()))
    {
        *problem = kNotJapanese;
        return false;
    }

    *table = ParseFhd(fhd);
    if (table->empty())
    {
        *problem = kNotJapanese;
        return false;
    }
    if (REIPAN_UNDUB_SECTOR_BASE + (archive->size + kSector - 1) / kSector >
        kMappedFileSector)
    {
        *problem = kNotJapanese;
        return false;
    }
    return true;
}

/* ---------------------------------------------------------------------------
 *  What this run plays
 * ------------------------------------------------------------------------ */

/* Made once by ReiPan_Undub_Bind() and never changed after, so any thread may
 * read it once it is published. */
struct State
{
    Archive archive;
    /* By this release's file number; start_sector 0 for a file not swapped. */
    std::vector<ReiPan_UndubFile> files;
    int streams = 0;
    int banks = 0;
    int movies = 0;
};

std::atomic<const State *> g_state{nullptr};

const State *GetState()
{
    return g_state.load(std::memory_order_acquire);
}

/* What this run started with, for the options screen.  Game thread. */
struct RunInfo
{
    bool bound = false;
    bool enabled = false;
    bool base_japanese = false;
    std::string disc;
    std::string problem;
};

RunInfo g_run;

std::unique_ptr<State> MakeState(const std::vector<FhdEntry> &local,
                                 const std::string &disc, std::string *problem)
{
    auto state = std::make_unique<State>();
    std::vector<FhdEntry> japanese;
    if (!OpenDisc(disc, &state->archive, &japanese, problem))
    {
        return nullptr;
    }

    std::unordered_map<std::string, size_t> by_path;
    for (size_t i = 0; i < japanese.size(); i++)
    {
        by_path.emplace(japanese[i].path, i);
    }

    /* This release's archive has to end below the Japanese sectors, or one of
     * its files would be read from the wrong disc. */
    for (size_t i = 0; i < local.size(); i++)
    {
        const FhdEntry &mine = local[i];
        if (mine.size != kNoFile &&
            (uint64_t)mine.sector + (mine.stored + kSector - 1) / kSector >
                REIPAN_UNDUB_SECTOR_BASE)
        {
            SDL_Log("ReiPan undub: file %zu sits at sector %u, past where the "
                    "Japanese disc starts", i, mine.sector);
            *problem = "The game data is not the European release ReiPan knows.";
            return nullptr;
        }
    }

    state->files.assign(local.size(), ReiPan_UndubFile{});
    int swapped = 0;
    for (size_t i = 0; i < local.size(); i++)
    {
        const FhdEntry &mine = local[i];
        const Kind kind = KindOf(mine.path);
        if (kind == Kind::None || mine.size == kNoFile)
        {
            continue;
        }

        const auto found = by_path.find(mine.path);
        if (found == by_path.end())
        {
            continue;
        }
        const FhdEntry &theirs = japanese[found->second];
        if (theirs.size == kNoFile)
        {
            continue;
        }
        if ((uint64_t)theirs.sector * kSector + theirs.stored > state->archive.size)
        {
            *problem = kIncomplete;
            return nullptr;
        }

        ReiPan_UndubFile &file = state->files[i];
        file.start_sector = REIPAN_UNDUB_SECTOR_BASE + theirs.sector;
        file.size = theirs.size;
        file.stored = theirs.stored;
        file.compressed = theirs.compressed;
        file.local_size = mine.size;
        swapped++;

        if (kind == Kind::Stream && EndsWith(mine.path, ".str"))
        {
            state->streams++;
        }
        else if (kind == Kind::Bank && EndsWith(mine.path, ".bd"))
        {
            state->banks++;
        }
        else if (kind == Kind::Movie)
        {
            state->movies++;
        }
    }

    if (swapped == 0)
    {
        *problem = kNotJapanese;
        return nullptr;
    }
    return state;
}

/* ---------------------------------------------------------------------------
 *  The file dialog
 * ------------------------------------------------------------------------ */

/* SDL hands the choice back on a thread of its own. */
struct Pick
{
    std::mutex mutex;
    std::string path;       /* guarded by mutex */
    std::string error;      /* guarded by mutex */
    std::atomic<bool> ready{false};
    std::atomic<bool> open{false};
};

Pick g_pick;
/* Why the disc chosen last cannot be used.  Game thread. */
std::string g_pick_problem;

void SDLCALL Picked(void *userdata, const char *const *filelist, int filter)
{
    (void)userdata;
    (void)filter;
    /* A null list is an error and an empty one a cancel. */
    if (filelist == nullptr || filelist[0] != nullptr)
    {
        std::lock_guard<std::mutex> lock(g_pick.mutex);
        g_pick.path = filelist != nullptr ? filelist[0] : "";
        g_pick.error = filelist != nullptr ? "" : SDL_GetError();
        g_pick.ready = true;
    }
    g_pick.open = false;
}

/* ---------------------------------------------------------------------------
 *  The captions
 * ------------------------------------------------------------------------ */

/* Rows in each of the caption table's five kinds (subtitle.c). */
constexpr int kCaptionRows[5] = {45, 40, 12, 7, 108};

/* One line of a caption, timed to the Japanese voice by
 * tools/undub_captions.py: the English frame count it must have, and the
 * Japanese one it gets. */
struct CaptionLine
{
    uint8_t kind;
    uint8_t row;
    uint8_t line;
    int16_t english;
    int16_t japanese;
};

constexpr CaptionLine kCaptionLines[] = {
#include "reipan_undub_captions.inc"
};

int16_t Short(const uint8_t *p)
{
    int16_t value;
    std::memcpy(&value, p, 2);
    return value;
}

void SetShort(uint8_t *p, int64_t value)
{
    const int16_t v = (int16_t)std::clamp<int64_t>(value, 1, 0x7fff);
    std::memcpy(p, &v, 2);
}

/* The caption's lines from `at`: where each frame count is, up to the line
 * that ends it (-1, -3, -4). */
std::vector<uint8_t *> CaptionFrames(uint8_t *top, size_t size, uint64_t at)
{
    std::vector<uint8_t *> frames;
    for (uint64_t line = at + 4; line + 4 <= size; line += 4)
    {
        const int msg = Short(top + line);
        if (msg == -1 || msg == -3 || msg == -4)
        {
            break;
        }
        frames.push_back(top + line + 2);
    }
    return frames;
}

/* The table's timing, when every English count is the one it was made for. */
bool TimeFromTable(int kind, int row, const std::vector<uint8_t *> &frames)
{
    const CaptionLine *first = nullptr;
    size_t count = 0;
    for (const CaptionLine &line : kCaptionLines)
    {
        if (line.kind == kind && line.row == row)
        {
            if (first == nullptr)
            {
                first = &line;
            }
            count++;
        }
    }
    if (first == nullptr || count != frames.size())
    {
        return false;
    }
    for (size_t i = 0; i < count; i++)
    {
        if (first[i].line != i || Short(frames[i]) != first[i].english)
        {
            return false;
        }
    }
    for (size_t i = 0; i < count; i++)
    {
        SetShort(frames[i], first[i].japanese);
    }
    return true;
}

/* Otherwise each count scaled by the ratio of the two recordings' lengths,
 * rounded on the running total so the caption ends where its voice would. */
void TimeByLength(const std::vector<uint8_t *> &frames, double ratio)
{
    int64_t was = 0;
    int64_t now = 0;
    for (uint8_t *frame : frames)
    {
        const int value = Short(frame);
        if (value <= 0)
        {
            continue;
        }
        was += value;
        const int64_t end = (int64_t)std::llround((double)was * ratio);
        const int64_t next = std::clamp<int64_t>(end - now, 1, 0x7fff);
        SetShort(frame, next);
        now += next;
    }
}

} // namespace

extern "C" {

void ReiPan_Undub_Bind(const void *fhd, size_t size)
{
    if (g_run.bound)
    {
        return;
    }
    g_run.bound = true;
    g_run.enabled = reipan_config.undub.enabled != 0;
    g_run.disc = reipan_config.undub.disc;

    if (!g_run.enabled)
    {
        return;
    }
    if (g_run.disc.empty())
    {
        g_run.problem = "Choose the Japanese disc to hear the Japanese voices.";
        return;
    }

    std::vector<uint8_t> bytes((const uint8_t *)fhd, (const uint8_t *)fhd + size);
    const std::vector<FhdEntry> local = ParseFhd(bytes);
    if (local.empty())
    {
        g_run.problem = "The game data could not be read.";
        return;
    }

    std::unique_ptr<State> state = MakeState(local, g_run.disc, &g_run.problem);
    if (state == nullptr)
    {
        SDL_Log("ReiPan undub: off -- %s", g_run.problem.c_str());
        return;
    }

    SDL_Log("ReiPan undub: %d voice and music streams, %d sound banks and %d "
            "movies from %s", state->streams, state->banks, state->movies,
            g_run.disc.c_str());
    /* Kept for the rest of the run: every reader looks into it. */
    g_state.store(state.release(), std::memory_order_release);
}

void ReiPan_Undub_SetBaseIsJapanese(void)
{
    if (!g_run.bound)
    {
        g_run.bound = true;
        g_run.enabled = reipan_config.undub.enabled != 0;
        g_run.disc = reipan_config.undub.disc;
    }
    g_run.base_japanese = true;
}

int ReiPan_Undub_IsActive(void)
{
    return GetState() != nullptr ? 1 : 0;
}

const ReiPan_UndubFile *ReiPan_Undub_GetFile(int file_no)
{
    const State *state = GetState();
    if (state == nullptr || file_no < 0 || (size_t)file_no >= state->files.size())
    {
        return nullptr;
    }
    const ReiPan_UndubFile &file = state->files[(size_t)file_no];
    return file.start_sector != 0 ? &file : nullptr;
}

int ReiPan_Undub_IsJapaneseSector(uint32_t sector)
{
    return sector >= REIPAN_UNDUB_SECTOR_BASE && GetState() != nullptr ? 1 : 0;
}

int ReiPan_Undub_Read(uint32_t sector, void *buf, size_t size)
{
    const State *state = GetState();
    if (state == nullptr || sector < REIPAN_UNDUB_SECTOR_BASE)
    {
        return -1;
    }
    if (buf == nullptr || size == 0)
    {
        return 1;
    }

    const Archive &archive = state->archive;
    const uint64_t offset = (uint64_t)(sector - REIPAN_UNDUB_SECTOR_BASE) * kSector;
    size_t have = offset < archive.size
                      ? (size_t)std::min<uint64_t>(size, archive.size - offset)
                      : 0;

    if (have != 0 &&
        ReiPan_FileReadAt(archive.path.c_str(), archive.base + offset, buf, have) == 0)
    {
        static std::atomic<int> reported{0};
        if (reported.fetch_add(1) < 8)
        {
            SDL_Log("ReiPan undub: could not read %zu bytes at sector %u of the "
                    "Japanese disc (%s)", have, sector - REIPAN_UNDUB_SECTOR_BASE,
                    archive.path.c_str());
        }
        have = 0;
    }
    if (have < size)
    {
        std::memset((uint8_t *)buf + have, 0, size - have);
    }
    return 1;
}

ReiPan_File *ReiPan_Undub_OpenArchive(uint32_t sector, int64_t *offset)
{
    const State *state = GetState();
    if (state == nullptr || sector < REIPAN_UNDUB_SECTOR_BASE)
    {
        return nullptr;
    }
    ReiPan_File *file = ReiPan_FileOpen(state->archive.path.c_str(), "rb");
    if (file != nullptr && offset != nullptr)
    {
        *offset = (int64_t)(state->archive.base +
                            (uint64_t)(sector - REIPAN_UNDUB_SECTOR_BASE) * kSector);
    }
    return file;
}

/*
 * Each caption runs its lines -- a message, or a blank (-2), for so many game
 * frames -- against its voice, until a -1 holds it blank for the rest of the
 * voice, a -3 ends it or a -4 starts it over.  The counts were set by the
 * English recordings, which a caption outlasts by about a tenth of a second;
 * a Japanese one runs anywhere from 0.44 to 3.1 times as long and pauses in
 * other places, and the Japanese disc captions almost none of them.  So each
 * caption takes the timing tools/undub_captions.py worked out from the speech
 * of both recordings (reipan_undub_captions.inc), when its English counts are
 * the ones that was made for.  Any other is scaled by the ratio of the two
 * recordings' lengths -- their sizes, as every voice with a caption has the
 * same rate and channels in both releases.  A caption with no voice, or one
 * whose voice is not swapped, is left as it is.
 */
void ReiPan_Undub_RetimeCaptions(void *data, size_t size)
{
    if (GetState() == nullptr || data == nullptr || size < 5 * 4)
    {
        return;
    }

    uint8_t *top = (uint8_t *)data;
    std::vector<uint32_t> done;
    int timed = 0;
    int scaled = 0;

    for (int kind = 0; kind < 5; kind++)
    {
        uint32_t table;
        std::memcpy(&table, top + kind * 4, 4);
        for (int row = 0; row < kCaptionRows[kind]; row++)
        {
            const uint64_t entry = (uint64_t)table + (uint64_t)row * 4;
            if (entry + 4 > size)
            {
                break;
            }
            uint32_t at;
            std::memcpy(&at, top + entry, 4);
            if ((uint64_t)at + 4 > size ||
                std::find(done.begin(), done.end(), at) != done.end())
            {
                continue;
            }
            done.push_back(at);

            const ReiPan_UndubFile *voice = ReiPan_Undub_GetFile(Short(top + at));
            if (voice == nullptr || voice->local_size == 0 || voice->local_size == kNoFile)
            {
                continue;
            }
            const std::vector<uint8_t *> frames = CaptionFrames(top, size, at);
            if (frames.empty())
            {
                continue;
            }
            if (TimeFromTable(kind, row, frames))
            {
                timed++;
            }
            else
            {
                TimeByLength(frames, (double)voice->size / (double)voice->local_size);
                scaled++;
            }
        }
    }
    SDL_Log("ReiPan undub: %d captions timed to the Japanese speech, %d to the "
            "length of the Japanese voice", timed, scaled);
}

void ReiPan_Undub_BrowseForDisc(void)
{
    /* These have to outlive the call: SDL reads them until the dialog answers. */
    static const SDL_DialogFileFilter kFilters[] = {
        {"Japanese disc (*.iso, IMG_BD.BIN, ZERO3.FHD)", "iso;bin;fhd"},
        {"All files", "*"},
    };
    if (g_pick.open.exchange(true))
    {
        return;
    }
    /* Where the disc chosen last is. */
    static std::string start;
    start = ParentOf(ForwardSlashes(reipan_config.undub.disc));

    /* OS dialogs belong to the window's thread (reipan_host.h). */
    ReiPan_HostRunOnMainThread(
        [](void *) {
            SDL_ShowOpenFileDialog(Picked, nullptr, ReiPanRml::GetWindow(), kFilters,
                                   (int)SDL_arraysize(kFilters),
                                   start.empty() ? nullptr : start.c_str(), false);
        },
        nullptr);
}

void ReiPan_Undub_ServiceBrowser(void)
{
    if (!g_pick.ready.exchange(false))
    {
        return;
    }
    std::string path;
    std::string error;
    {
        std::lock_guard<std::mutex> lock(g_pick.mutex);
        path = g_pick.path;
        error = g_pick.error;
    }

    if (path.empty())
    {
        SDL_Log("ReiPan undub: the file dialog failed: %s", error.c_str());
        g_pick_problem = "The file dialog could not be opened. Set disc under "
                         "[undub] in reipan.ini instead.";
        return;
    }

    Archive archive;
    std::vector<FhdEntry> table;
    if (!OpenDisc(path, &archive, &table, &g_pick_problem))
    {
        SDL_Log("ReiPan undub: %s cannot be used: %s", path.c_str(),
                g_pick_problem.c_str());
        return;
    }
    g_pick_problem.clear();

    if (path.size() >= sizeof(reipan_config.undub.disc))
    {
        g_pick_problem = "The path of that disc is too long.";
        return;
    }
    SDL_strlcpy(reipan_config.undub.disc, path.c_str(), sizeof(reipan_config.undub.disc));
    reipan_config.undub.enabled = 1;
    if (!ReiPan_ConfigSave())
    {
        SDL_Log("ReiPan undub: could not save the Japanese disc %s", path.c_str());
    }
    SDL_Log("ReiPan undub: the player chose %s", path.c_str());
}

int ReiPan_Undub_IsBrowsing(void)
{
    return g_pick.open.load() ? 1 : 0;
}

} // extern "C"

std::string ReiPan_Undub_GetStatus()
{
    if (!g_pick_problem.empty())
    {
        return g_pick_problem;
    }
    if (g_run.base_japanese)
    {
        return "The game data is the Japanese release already: it speaks Japanese.";
    }
    if (ReiPan_Undub_IsRestartPending())
    {
        return "Restart ReiPan to apply the change.";
    }
    if (GetState() != nullptr)
    {
        return "Playing the Japanese voices, sound effects and movies.";
    }
    return g_run.enabled ? g_run.problem : std::string();
}

bool ReiPan_Undub_IsRestartPending()
{
    if (!g_run.bound || g_run.base_japanese)
    {
        return false;
    }
    const bool enabled = reipan_config.undub.enabled != 0;
    return enabled != g_run.enabled ||
           (enabled && g_run.disc != reipan_config.undub.disc);
}
