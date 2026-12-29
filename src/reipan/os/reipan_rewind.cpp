/* ==========================================================================
 *  reipan_rewind.cpp  (going back to a moment of the current tick)
 *
 *  Two kinds of memory.  Watched regions are large and mostly still: the system
 *  tells which pages were written (Windows' write watch), and only those are
 *  copied.  Blocks -- the static variables -- are small and copied whole.
 *
 *  M is the moment of the mark, E the end of the tick.  For a region, `kept`
 *  holds M for every page, and `since` lists the pages written after it; at E
 *  those are the only ones where the two can differ.
 * ======================================================================== */

#include "reipan_rewind.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <vector>

#include "ingame/ingame_wrk.h"      /* ingame_wrk, one of the game's variables */
#include "system/pad/pad.h"         /* pad_wrk, another                        */

#if defined(_WIN32)
/* By hand: <windows.h> clashes with the EE kernel shim (see iop_host.cpp). */
extern "C" __declspec(dllimport) void *__stdcall VirtualAlloc(
    void *addr, size_t size, unsigned long type, unsigned long protect);
extern "C" __declspec(dllimport) unsigned int __stdcall GetWriteWatch(
    unsigned long flags, void *base, size_t size, void **addresses,
    uintptr_t *count, unsigned long *granularity);
#define REWIND_MEM_COMMIT       0x00001000ul
#define REWIND_MEM_RESERVE      0x00002000ul
#define REWIND_MEM_WRITE_WATCH  0x00200000ul
#define REWIND_PAGE_READWRITE   0x04ul
#endif

/* What GetWriteWatch() is told: whether the pages it names count as unwritten
 * from then on.  The next write to each of them is then a page fault, so a
 * picture that did this going back and returning paid for all of them twice. */
#define REWIND_WATCH_KEEP       0x00ul
#define REWIND_WATCH_RESET      0x01ul

extern "C" {
extern char reipan_rewind_data_first[64];
extern char reipan_rewind_data_last[64];
extern char reipan_rewind_bss_first[64];
extern char reipan_rewind_bss_last[64];
}

namespace
{

constexpr size_t kPage = 4096;

struct Region
{
    unsigned char *base = nullptr;
    size_t size = 0;
    unsigned char *kept = nullptr;      /* M, as large as the region         */
    std::vector<unsigned char> listed;  /* a page: 1 when it is in `since`   */
    std::vector<size_t> since;          /* pages written after M             */
    std::vector<unsigned char> end;     /* E, for the pages of `since`       */
    std::vector<unsigned char> differs; /* one of those: 0 when its E is M   */
    std::vector<void *> written;        /* the system's answer               */
};

struct Block
{
    unsigned char *base = nullptr;
    size_t size = 0;
    std::vector<unsigned char> kept;
    std::vector<unsigned char> end;
    std::vector<unsigned char> differs; /* a page of it: 0 when its E is M   */
};

/* Both are filled from static initialisers. */
std::vector<Region> &Regions()
{
    static std::vector<Region> regions;
    return regions;
}

std::vector<Block> &Blocks()
{
    static std::vector<Block> blocks;
    return blocks;
}

std::recursive_mutex &Lock()
{
    static std::recursive_mutex lock;
    return lock;
}

/* The heap's own, always the last one taken: the game allocates while it holds
 * the loader's lock, and the loader takes that one inside Lock(). */
std::mutex &HeapLock()
{
    static std::mutex lock;
    return lock;
}

size_t g_mark_bytes = 0;
size_t g_view_bytes = 0;

/* ---- the game's `new` --------------------------------------------------- */

/* Everything it knows is in the heap itself, so going back takes back what was
 * allocated and freed too.  Sizes are rounded to one of four steps between two
 * powers of two, and a freed block waits for the next of its size. */
constexpr size_t kHeapSize = 64u << 20;
constexpr int kClasses = 96;

struct HeapHead
{
    size_t top;
    void *free[kClasses];
};

struct alignas(16) BlockHead
{
    int size_class;
};

unsigned char *g_heap = nullptr;

void *MapMemory(size_t size, bool watched)
{
#if defined(_WIN32)
    return VirtualAlloc(nullptr, size,
                        REWIND_MEM_RESERVE | REWIND_MEM_COMMIT |
                            (watched ? REWIND_MEM_WRITE_WATCH : 0),
                        REWIND_PAGE_READWRITE);
#else
    (void)watched;
    return std::calloc(1, size);
#endif
}

/* The pages of `region` written since this was last asked with
 * REWIND_WATCH_RESET, which only the mark does, into region.written. */
void TakeWritten(Region &region, unsigned long how)
{
#if defined(_WIN32)
    size_t size = region.size;
    if (region.base == g_heap)
    {
        /* The heap grows into its region; the system takes its time over the
         * rest, written or not. */
        size = (reinterpret_cast<const HeapHead *>(g_heap)->top + kPage - 1) / kPage * kPage;
    }
    region.written.resize(size / kPage);
    uintptr_t count = region.written.size();
    unsigned long granularity = 0;
    if (GetWriteWatch(how, region.base, size,
                      region.written.data(), &count, &granularity) != 0)
    {
        count = 0;
    }
    region.written.resize(count);
#else
    (void)how;
    region.written.clear();
#endif
}

void NoteWritten(Region &region, unsigned long how)
{
    TakeWritten(region, how);
    for (void *address : region.written)
    {
        const size_t page = (size_t)((unsigned char *)address - region.base) / kPage;
        if (region.listed[page] == 0)
        {
            region.listed[page] = 1;
            region.since.push_back(page);
        }
    }
}

/* Most of these pages are the same at M and E, or come out of the picture as
 * they went in, and reading two costs less than writing one. */
bool GoBack(unsigned char *now, unsigned char *end, const unsigned char *kept, size_t size)
{
    if (std::memcmp(now, kept, size) == 0)
    {
        return false;
    }
    std::memcpy(end, now, size);
    std::memcpy(now, kept, size);
    g_view_bytes += size * 2;
    return true;
}

void Return(unsigned char *now, const unsigned char *then, size_t size)
{
    if (std::memcmp(now, then, size) != 0)
    {
        std::memcpy(now, then, size);
        g_view_bytes += size;
    }
}

bool Within(const void *data, const char *first, const char *last)
{
    return (const char *)data > first && (const char *)data < last;
}

/* The game's static variables.  That they lie between the two markers is the
 * linker's doing, so ask a few on either side. */
bool FindStatics()
{
    static bool found = false;
    static bool tried = false;
    if (tried)
    {
        return found;
    }
    tried = true;

    static int outside = 0;     /* the port's own: must not be taken back */
    const char *data_first = reipan_rewind_data_first;
    const char *data_last = reipan_rewind_data_last;
    const char *bss_first = reipan_rewind_bss_first;
    const char *bss_last = reipan_rewind_bss_last;
    found = data_first < data_last && bss_first < bss_last &&
            Within(pad_wrk, bss_first, bss_last) &&
            (Within(&ingame_wrk, data_first, data_last) ||
             Within(&ingame_wrk, bss_first, bss_last)) &&
            !Within(&outside, bss_first, bss_last);
    if (!found)
    {
        std::fprintf(stderr, "ReiPan rewind: the game's variables are not where "
                             "they are expected\n");
        return false;
    }
    ReiPan_RewindAdd((void *)data_first, (size_t)(data_last - data_first));
    ReiPan_RewindAdd((void *)bss_first, (size_t)(bss_last - bss_first));
    return true;
}

size_t ClassSize(int size_class)
{
    return (size_t)(4 + size_class % 4) << (size_class / 4 + 2);
}

int ClassOf(size_t size)
{
    int size_class = 0;
    while (size_class < kClasses && ClassSize(size_class) < size)
    {
        size_class++;
    }
    return size_class;
}

bool InHeap(const void *data)
{
    return g_heap != nullptr && data >= g_heap && data < g_heap + kHeapSize;
}

void HeapFree(void *data)
{
    const std::lock_guard<std::mutex> guard(HeapLock());
    HeapHead *heap = reinterpret_cast<HeapHead *>(g_heap);
    const int size_class = (static_cast<BlockHead *>(data) - 1)->size_class;
    *static_cast<void **>(data) = heap->free[size_class];
    heap->free[size_class] = data;
}

} // namespace

extern "C" {

void *ReiPan_RewindAlloc(size_t size)
{
    size = (size + kPage - 1) / kPage * kPage;
    Region region;
    region.base = static_cast<unsigned char *>(MapMemory(size, true));
    if (region.base == nullptr)
    {
        return nullptr;
    }
    region.size = size;
    void *const base = region.base;
    const std::lock_guard<std::recursive_mutex> guard(Lock());
    Regions().push_back(std::move(region));
    return base;
}

int ReiPan_RewindAdd(void *data, size_t size)
{
    Block block;
    block.base = static_cast<unsigned char *>(data);
    block.size = size;
    Blocks().push_back(std::move(block));
    return 1;
}

int ReiPan_RewindWorks(void)
{
#if defined(_WIN32)
    return FindStatics() ? 1 : 0;
#else
    return 0;       /* no write watch here yet (native-fps.md, stage 3) */
#endif
}

void ReiPan_RewindMark(void)
{
    if (!ReiPan_RewindWorks())
    {
        return;
    }
    const std::lock_guard<std::recursive_mutex> guard(Lock());
    g_mark_bytes = 0;
    for (Region &region : Regions())
    {
        if (region.kept == nullptr)
        {
            region.kept = static_cast<unsigned char *>(MapMemory(region.size, false));
            region.listed.assign(region.size / kPage, 0);
            if (region.kept == nullptr)
            {
                std::abort();
            }
        }
        NoteWritten(region, REWIND_WATCH_RESET);
        for (const size_t page : region.since)
        {
            std::memcpy(region.kept + page * kPage, region.base + page * kPage, kPage);
            region.listed[page] = 0;
        }
        g_mark_bytes += region.since.size() * kPage;
        region.since.clear();
    }
    for (Block &block : Blocks())
    {
        block.kept.assign(block.base, block.base + block.size);
        g_mark_bytes += block.size;
    }
}

void ReiPan_RewindEnter(void)
{
    Lock().lock();
    g_view_bytes = 0;
    for (Region &region : Regions())
    {
        NoteWritten(region, REWIND_WATCH_KEEP);
        region.end.resize(region.since.size() * kPage);
        region.differs.resize(region.since.size());
        for (size_t i = 0; i < region.since.size(); i++)
        {
            const size_t at = region.since[i] * kPage;
            region.differs[i] = GoBack(region.base + at, region.end.data() + i * kPage,
                                       region.kept + at, kPage);
        }
    }
    for (Block &block : Blocks())
    {
        block.end.resize(block.size);
        block.differs.resize((block.size + kPage - 1) / kPage);
        for (size_t at = 0; at < block.size; at += kPage)
        {
            block.differs[at / kPage] = GoBack(block.base + at, block.end.data() + at,
                                               block.kept.data() + at,
                                               std::min(kPage, block.size - at));
        }
    }
}

void ReiPan_RewindLeave(void)
{
    for (Region &region : Regions())
    {
        /* Where the picture wrote and the tick had not, E is M.  Those pages
         * come up again in the tick's next picture, as if the tick had. */
        TakeWritten(region, REWIND_WATCH_KEEP);
        for (void *address : region.written)
        {
            const size_t page = (size_t)((unsigned char *)address - region.base) / kPage;
            if (region.listed[page] == 0)
            {
                Return(region.base + page * kPage, region.kept + page * kPage, kPage);
            }
        }
        for (size_t i = 0; i < region.since.size(); i++)
        {
            const size_t at = region.since[i] * kPage;
            Return(region.base + at,
                   region.differs[i] != 0 ? region.end.data() + i * kPage : region.kept + at,
                   kPage);
        }
    }
    for (Block &block : Blocks())
    {
        for (size_t at = 0; at < block.size; at += kPage)
        {
            Return(block.base + at,
                   (block.differs[at / kPage] != 0 ? block.end : block.kept).data() + at,
                   std::min(kPage, block.size - at));
        }
    }
    Lock().unlock();
}

void ReiPan_RewindLock(void)
{
    Lock().lock();
}

void ReiPan_RewindUnlock(void)
{
    Lock().unlock();
}

void ReiPan_RewindCopied(size_t *mark, size_t *view)
{
    *mark = g_mark_bytes;
    *view = g_view_bytes;
}

void *ReiPan_RewindNew(size_t size)
{
    size = size < sizeof(void *) ? sizeof(void *) : size;
    const std::lock_guard<std::mutex> guard(HeapLock());
    if (g_heap == nullptr)
    {
        g_heap = static_cast<unsigned char *>(ReiPan_RewindAlloc(kHeapSize));
        if (g_heap == nullptr)
        {
            std::abort();
        }
        reinterpret_cast<HeapHead *>(g_heap)->top = (sizeof(HeapHead) + 15) / 16 * 16;
    }
    HeapHead *heap = reinterpret_cast<HeapHead *>(g_heap);
    const int size_class = ClassOf(size);
    if (size_class == kClasses)
    {
        std::abort();
    }

    void *data = heap->free[size_class];
    if (data != nullptr)
    {
        heap->free[size_class] = *static_cast<void **>(data);
    }
    else
    {
        const size_t need = sizeof(BlockHead) + (ClassSize(size_class) + 15) / 16 * 16;
        if (heap->top + need > kHeapSize)
        {
            std::fprintf(stderr, "ReiPan rewind: the game's heap is full\n");
            std::abort();
        }
        BlockHead *head = reinterpret_cast<BlockHead *>(g_heap + heap->top);
        heap->top += need;
        head->size_class = size_class;
        data = head + 1;
    }
    return std::memset(data, 0, size);
}

} // extern "C"

/* `delete` anywhere, for a block from either heap: the standard library's own
 * `new` is malloc(). */
void operator delete(void *data) noexcept
{
    if (InHeap(data))
    {
        HeapFree(data);
        return;
    }
    std::free(data);
}
void operator delete[](void *data) noexcept { operator delete(data); }
void operator delete(void *data, size_t) noexcept { operator delete(data); }
void operator delete[](void *data, size_t) noexcept { operator delete(data); }
