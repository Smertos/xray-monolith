// Correct pairs must work, and support/allocation_check.c must catch wrong ones.
#include <cstdint>
#include <cstdlib>
#include <malloc.h>
#include <memory>
#include <string_view>

int main(int count, char** arguments)
{
    struct alignas(64) Wide
    {
        char data[64];
    };
    void* volatile aligned = _aligned_malloc(100, 64);
    void* volatile ordinary = std::malloc(100);
    const auto wide = std::make_unique<Wide>();
    if (reinterpret_cast<std::uintptr_t>(aligned) % 64 || reinterpret_cast<std::uintptr_t>(wide.get()) % 64)
        return 1;

    const std::string_view mode = count > 1 ? arguments[1] : "";
    if (mode == "free-aligned")
        std::free(aligned);
    if (mode == "aligned-free-ordinary")
        _aligned_free(ordinary);
    _aligned_free(aligned);
    std::free(ordinary);
    return 0;
}
