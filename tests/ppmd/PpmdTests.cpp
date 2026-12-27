// Packs and unpacks data with PPMd. Its blocks once had the size that they need
// with 32-bit pointers, so on 64-bit systems they overlapped each other.
#include "stdafx.h"
#include "ppmd_compressor.h"

#include <cstring>
#include <iostream>
#include <random>
#include <string_view>
#include <vector>

namespace ppmd_tests
{
bool survives(const std::vector<u8>& source, std::string_view what, u32 largest_result)
{
    std::vector<u8> packed(source.size() * 2 + 4096);
    std::vector<u8> unpacked(source.size() + 4096);
    const u32 packed_size = ppmd_compress(packed.data(), static_cast<u32>(packed.size()), source.data(),
        static_cast<u32>(source.size()));
    const u32 size = ppmd_decompress(unpacked.data(), static_cast<u32>(unpacked.size()), packed.data(), packed_size);
    if (size == source.size() && std::memcmp(unpacked.data(), source.data(), size) == 0 &&
        packed_size <= largest_result)
        return true;
    std::cerr << "FAIL: " << what << ": " << source.size() << " bytes became " << packed_size << ", then " << size
              << '\n';
    return false;
}
} // namespace ppmd_tests

int PpmdTests(int, char**)
{
    using namespace ppmd_tests;
    std::mt19937 random(1);
    bool ok = true;

    std::vector<u8> text;
    while (text.size() < 200000)
        for (const char character : std::string_view("the quick brown stalker jumps over the lazy pseudodog "))
            text.push_back(random() % 40 ? u8(character) : u8('a' + random() % 26));
    for (const std::size_t size : {std::size_t(1), std::size_t(100), text.size()})
        ok &= survives({text.begin(), text.begin() + size}, "text", static_cast<u32>(size / 2 + 100));

    // Fills the memory of the model several times, so that it frees and joins blocks.
    std::vector<u8> noise(3000000);
    for (u8& value : noise)
        value = u8(random());
    ok &= survives(noise, "noise", static_cast<u32>(noise.size() * 11 / 10));
    return ok ? 0 : 1;
}
