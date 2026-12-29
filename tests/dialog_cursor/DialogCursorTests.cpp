// The game and its main menu each have a stack of dialogs, and both run in every
// frame. Only the one that the player sees may show or hide the cursor.
#include "StdAfx.h"

#include "GamePersistent.h"
#include "HUDManager.h"
#include "MainMenu.h"
#include "UICursor.h"
#include "UIGameCustom.h"
#include "ui/UIDialogWnd.h"
#include "ui/UIXmlInit.h"
#include "../xrEngine/XR_IOConsole.h"
#include "../xrEngine/xr_input.h"
#include "../xrEngine/xr_ioc_cmd.h"
#include "xr_level_controller.h"

#include <cstdio>
#include <cstdlib>

extern ENGINE_API bool g_dedicated_server;

namespace dialog_cursor_tests
{
// An explicit instantiation may name a private member.
template <auto Flags, auto Active>
struct RevealMenu
{
    friend void set_menu_active(CMainMenu& menu, bool active) { (menu.*Flags).set(Active, active); }
};
void set_menu_active(CMainMenu& menu, bool active);
template struct RevealMenu<&CMainMenu::m_Flags, CMainMenu::flActive>;

template <auto GameUI>
struct RevealHud
{
    friend void set_game_ui(CHUDManager& hud, CUIGameCustom* game) { hud.*GameUI = game; }
};
void set_game_ui(CHUDManager& hud, CUIGameCustom* game);
template struct RevealHud<&CHUDManager::pUIGame>;

template <auto Cursor>
struct RevealCursor
{
    friend void set_cursor(ui_core& ui, CUICursor* cursor) { ui.*Cursor = cursor; }
};
void set_cursor(ui_core& ui, CUICursor* cursor);
template struct RevealCursor<&ui_core::m_pUICursor>;

template <auto Colors>
struct RevealColors
{
    friend void set_no_colors() { *Colors = xr_new<std::remove_pointer_t<std::remove_pointer_t<decltype(Colors)>>>(); }
};
void set_no_colors();
template struct RevealColors<&CUIXmlInit::m_pColorDefs>;

void require(bool condition, const char* message, const char* place)
{
    if (condition)
        return;
    std::fprintf(stderr, "FAIL: %s: %s\n", place, message);
    std::fflush(stderr);
    std::_Exit(EXIT_FAILURE);
}

// Objects that load files of the game when they are constructed. The tested code
// only reads the pointers and flags that the test sets.
template <typename T>
T& unconstructed()
{
    return *static_cast<T*>(xr_malloc(sizeof(T)));
}

struct Dialog : CUIDialogWnd
{
    explicit Dialog(bool cursor = true)
    {
        AllowCursor(cursor);
        AllowCenterCursor(false); // that needs a window
    }
    bool WantsTextInput() const override { return typing; }
    bool typing = false;
};

CMainMenu* menu = nullptr;
CUIGameCustom* game = nullptr;

// Checks the cursor after each holder, because either of them may run last.
void require_cursor(bool visible, const char* place)
{
    CDialogHolder* const orders[][2] = {{menu, game}, {game, menu}};
    for (const auto& order : orders)
    {
        for (CDialogHolder* holder : order)
            if (holder)
                holder->CDialogHolder::OnFrame();
        for (CDialogHolder* holder : order)
        {
            if (!holder)
                continue;
            holder->CDialogHolder::OnFrame();
            require(GetUICursor().IsVisible() == visible,
                visible ? "the cursor is missing" : "the cursor is visible", place);
        }
    }
}

// As CMainMenu::Activate() does it
// Stands for r5_capture and counts its calls.
struct CaptureCommand final : IConsole_Command
{
    CaptureCommand() : IConsole_Command("r5_capture") { bEmptyArgsHandled = TRUE; }
    void Execute(LPCSTR) override { ++calls; }
    int calls = 0;
};

void open_menu(Dialog& start)
{
    set_menu_active(*menu, true);
    start.ShowDialog(false);
}

void the_capture_key_works_in_the_menu(Dialog& start)
{
    Console = xr_new<CConsole>();
    CCC_RegisterInput();
    static CaptureCommand capture;
    Console->AddCommand(&capture);
    bindConsoleCmds.bind(DIK_F10, "r5_capture");
    menu->IR_Capture();
    const auto press = [](int calls, const char* step) {
        const int before = capture.calls;
        menu->IR_OnKeyboardPress(DIK_F10);
        if (capture.calls - before == calls)
            return;
        std::fprintf(stderr, "FAIL: %s: the capture key must start %d captures\n", step, calls);
        std::exit(EXIT_FAILURE);
    };
    press(1, "main menu");
    start.typing = true;
    press(0, "text field");
    start.typing = false;
    press(1, "after the text field");
    menu->IR_Release();
}

void close_menu(Dialog& start)
{
    set_menu_active(*menu, false);
    start.HideDialog();
}
} // namespace dialog_cursor_tests

int DialogCursorTests(int, char**)
{
    using namespace dialog_cursor_tests;

    Core._initialize("dialog_cursor", nullptr, FALSE);
    // Without these, the main menu loads files of the game when it is constructed.
    g_dedicated_server = true;
    FS.append_path("$game_config$", "./", nullptr, FALSE);
    set_no_colors();

    CGamePersistent& persistent = unconstructed<CGamePersistent>();
    g_pGamePersistent = &persistent;
    persistent.m_pUI_core = &unconstructed<ui_core>();
    set_cursor(*persistent.m_pUI_core, &unconstructed<CUICursor>());
    pInput = xr_new<CInput>();
    menu = xr_new<CMainMenu>();

    Dialog start, message_box, inventory, talk;
    Dialog pda_in_hand(false);

    open_menu(start);
    require_cursor(true, "main menu before a level");
    the_capture_key_works_in_the_menu(start);
    message_box.ShowDialog(false);
    require_cursor(true, "message box over the main menu");
    message_box.HideDialog();
    require_cursor(true, "main menu after a message box");
    close_menu(start);
    require_cursor(false, "loading a level");

    CHUDManager& hud = unconstructed<CHUDManager>();
    g_hud = &hud;
    game = xr_new<CUIGameCustom>();
    set_game_ui(hud, game);
    require_cursor(false, "level");

    open_menu(start);
    require_cursor(true, "menu in a level");
    message_box.ShowDialog(false);
    require_cursor(true, "message box over the menu in a level");
    message_box.HideDialog();
    require_cursor(true, "menu in a level after a message box");
    close_menu(start);
    require_cursor(false, "back in the level");

    inventory.ShowDialog(false);
    require_cursor(true, "inventory");
    talk.ShowDialog(false);
    require_cursor(true, "second dialog");
    talk.HideDialog();
    require_cursor(true, "inventory after the second dialog");
    open_menu(start);
    require_cursor(true, "menu over the inventory");
    close_menu(start);
    require_cursor(true, "inventory after the menu");

    // What an interrupted change of dialogs may leave behind
    GetUICursor().Hide();
    require_cursor(true, "inventory without its cursor");
    inventory.HideDialog();
    require_cursor(false, "level after the inventory");
    GetUICursor().Show();
    require_cursor(false, "level with a left cursor");

    pda_in_hand.ShowDialog(false);
    require_cursor(false, "dialog that needs no cursor");
    open_menu(start);
    require_cursor(true, "menu over a dialog that needs no cursor");
    close_menu(start);
    require_cursor(false, "dialog that needs no cursor after the menu");

    std::puts("dialog cursor: ok");
    std::fflush(stdout);
    // The unfinished objects must not be destroyed.
    std::_Exit(EXIT_SUCCESS);
}
