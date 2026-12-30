// Which presses of Escape open the pause menu, and which close it
#include "MainMenuEscape.h"

#include <cstdio>
#include <cstdlib>
#include <vector>

namespace main_menu_escape_tests
{
using xray::main_menu::EscapeKey;

void require(bool condition, const char* message)
{
    if (condition)
        return;
    std::fprintf(stderr, "FAIL: %s\n", message);
    std::fflush(stderr);
    std::_Exit(EXIT_FAILURE);
}

// The game loop: keys, then a new frame, then its picture. While the menu opens, the
// first press goes to the level and later ones of the same frame as well.
struct GameLoop
{
    explicit GameLoop(std::uint32_t frame_ms) : frame_ms(frame_ms) {}

    void frame(int presses)
    {
        for (int press = 0; press != presses; ++press)
        {
            if (!menu)
            {
                menu = true;
                key.menu_opened();
            }
            else if (menu_has_keys && key.closes_menu(number, now_ms))
                menu = menu_has_keys = false;
        }
        ++number;
        menu_has_keys = menu;
        if (menu)
            key.menu_drawn(number, now_ms);
        now_ms += frame_ms;
    }

    std::uint32_t frame_ms;
    std::uint32_t number = 7;
    std::uint32_t now_ms = 0xffffff00; // The clock starts again soon.
    bool menu = false;
    bool menu_has_keys = false;
    EscapeKey key;
};
} // namespace main_menu_escape_tests

int MainMenuEscapeTests(int, char**)
{
    using namespace main_menu_escape_tests;

    for (const std::uint32_t frame_ms : {5u, 33u, 150u, 1000u})
    {
        // Several presses, because the first seems to do nothing
        for (const std::vector<int>& presses : {std::vector{1}, {2}, {3}, {1, 1}, {2, 2}, {0, 2, 1}})
        {
            GameLoop loop(frame_ms);
            for (int count : presses)
                loop.frame(count);
            require(loop.menu, "a press before the first picture closed the menu");
            for (std::uint32_t seen = 0; seen < EscapeKey::ReactionMs; seen += frame_ms)
                loop.frame(0);
            loop.frame(1);
            require(!loop.menu, "Escape does not close a menu that the player sees");
            loop.frame(1);
            require(loop.menu, "Escape does not open the menu again");
        }
    }
    std::puts("main menu escape: ok");
    return EXIT_SUCCESS;
}
