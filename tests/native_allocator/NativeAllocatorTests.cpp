// Engine code mixes the engine allocator with the C++ and C ones. That works on
// Windows, where the global operators forward to xrMemory. The native build
// keeps the operators of the C++ library, so every pair must work as well.
#include "stdafx.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

// xrCore expects these from the engine executable.
XRCORE_API u32 build_id = 0;
XRCORE_API LPCSTR build_date = "";
xr_string get_modded_exes_version_string() { return ""; }
LPCSTR get_modded_exes_name() { return ""; }
enum Console_mark : int;
bool is_console_mark(Console_mark) { return false; }

namespace
{
void require(bool condition, const char* message)
{
    if (condition)
        return;
    std::fprintf(stderr, "FAIL: %s\n", message);
    std::_Exit(EXIT_FAILURE);
}

int live_objects = 0;

struct Params
{
    Params() { ++live_objects; }
    virtual ~Params() { --live_objects; }
    u32 payload[8] = {};
};

struct GroupingParams : Params
{
    u32 more[64] = {};
};

struct Other
{
    virtual ~Other() = default;
    u32 value = 0;
};

// The Params part does not start at the address of the allocation.
struct Mixed : Other, GroupingParams
{
};

// steering_behaviour deletes behaviours and their parameters this way.
void xr_new_pairs_with_delete()
{
    Params* params = xr_new<GroupingParams>();
    delete params;
    Params* mixed = xr_new<Mixed>();
    delete mixed;
    std::unique_ptr<Params>(xr_new<GroupingParams>());
    require(live_objects == 0, "an object was not destroyed");
}

void new_pairs_with_xr_delete()
{
    Params* params = new GroupingParams;
    xr_delete(params);
    Params* mixed = new Mixed;
    xr_delete(mixed);
    require(live_objects == 0, "an object was not destroyed");
}

void raw_blocks_pair_with_the_c_library()
{
    for (const size_t size : {size_t(0), size_t(1), size_t(24), size_t(500), size_t(5000000)})
    {
        void* engine = xr_malloc(size);
        require(engine && reinterpret_cast<std::uintptr_t>(engine) % 16 == 0,
            "a block is missing or misaligned");
        std::free(engine);
        void* library = std::malloc(size + 1);
        xr_free(library);
        char* array = xr_alloc<char>(static_cast<u32>(size + 1));
        delete[] array;
    }
    char* text = strdup("wpn_ak74");
    xr_free(text);
}

// The Windows allocator zeroes new blocks and the part that a realloc adds.
void new_memory_is_zeroed()
{
    for (size_t size = 1; size < 3000; size = size * 3 / 2 + 1)
    {
        void* dirty = std::malloc(size);
        std::memset(dirty, 0xcd, size);
        std::free(dirty);

        u8* block = static_cast<u8*>(xr_malloc(size));
        for (size_t index = 0; index != size; ++index)
            require(block[index] == 0, "a new block was not zeroed");
        std::memset(block, 0xab, size);
        const size_t grown = size * 4;
        block = static_cast<u8*>(xr_realloc(block, grown));
        for (size_t index = 0; index != grown; ++index)
            require(block[index] == (index < size ? 0xab : 0),
                "a grown block lost its data or was not zeroed");
        block = static_cast<u8*>(xr_realloc(block, 1));
        require(block && block[0] == 0xab, "a shrunk block lost its data");
        block = static_cast<u8*>(xr_realloc(block, 0));
        require(block, "an empty request freed the block");
        xr_free(block);
    }
}

// Sizes that share a block, so that its end is reused without a new allocation.
void regrown_memory_is_zeroed()
{
    void* recycled[8];
    for (size_t size = 24; size < 1200; size += 8)
        for (size_t smaller = size > 40 ? size - 40 : 1; smaller < size; ++smaller)
        {
            for (void*& block : recycled)
                std::memset(block = std::malloc(size + 24), 0xcd, size + 24);
            for (void*& block : recycled)
                std::free(block);

            u8* block = static_cast<u8*>(xr_malloc(1));
            block = static_cast<u8*>(xr_realloc(block, size));
            std::memset(block, 0xab, size);
            block = static_cast<u8*>(xr_realloc(block, smaller));
            block = static_cast<u8*>(xr_realloc(block, size + 20));
            for (size_t index = 0; index != size + 20; ++index)
                require(block[index] == (index < smaller ? 0xab : 0),
                    "a block that shrank and grew again was not zeroed");
            xr_free(block);
        }
}
// Otherwise the process stays as large as the largest moment of the game.
void large_blocks_go_back_to_the_system()
{
    size_t used = 0;
    size_t unused = 0;
    // A sanitizer has an allocator of its own and reports nothing.
    if (!heap_usage(used, unused) || used == 0)
        return;
    constexpr size_t image = 16 * 1024 * 1024;
    // Without a fixed limit, glibc keeps every later block that is smaller than this one.
    void* first = xr_malloc(image * 3 / 2);
    xr_free(first);
    constexpr size_t count = 8;
    void* images[count];
    void* between[count];
    for (size_t index = 0; index != count; ++index)
    {
        images[index] = xr_malloc(image);
        // Large enough to end up behind the image and not in an older gap.
        between[index] = xr_malloc(900 * 1024);
    }
    size_t used_by_images = 0;
    heap_usage(used_by_images, unused);
    require(used_by_images >= used + count * image, "large blocks were not counted");
    for (void* block : images)
        xr_free(block);
    heap_usage(used, unused);
    require(used + count * image <= used_by_images && unused < image,
        "the allocator kept large blocks that were freed");
    for (void* block : between)
        xr_free(block);
}
} // namespace

int main()
{
    // Before and after the memory system starts: static objects allocate early.
    for (int round = 0; round != 2; ++round)
    {
        xr_new_pairs_with_delete();
        new_pairs_with_xr_delete();
        raw_blocks_pair_with_the_c_library();
        new_memory_is_zeroed();
        regrown_memory_is_zeroed();
        if (round == 0)
            Core._initialize("native_allocator", nullptr, FALSE);
    }
    large_blocks_go_back_to_the_system();
    std::puts("native allocator: ok");
    std::fflush(stdout);
    // The core is not made to be destroyed without a full shutdown.
    std::_Exit(EXIT_SUCCESS);
}
