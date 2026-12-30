// The server tells an owner to drop an item that the client does not have yet,
// because its spawn is postponed. The owner must skip the event.
// Also: a launcher releases the rocket of the event, and not another one.
#include "StdAfx.h"

#include "Car.h"
#include "CustomRocket.h"
#include "InventoryBox.h"
#include "Level.h"
#include "RocketLauncher.h"
#include "ai/trader/ai_trader.h"
#include "ai_space.h"
#include "xrMessages.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace ownership_event_tests
{
constexpr u16 missing_item = 1234;

void require(bool condition, const char* message)
{
    if (condition)
        return;
    std::fprintf(stderr, "FAIL: %s\n", message);
    std::fflush(stderr);
    std::_Exit(EXIT_FAILURE);
}

// Objects that need files of the game when they are constructed. Without an item,
// the tested code only uses their ID.
template <typename T>
T& unconstructed()
{
    void* memory = xr_malloc(sizeof(T));
    std::memset(memory, 0, sizeof(T));
    return *static_cast<T*>(memory);
}

int skipped_events()
{
    int count = 0;
    xr_string line;
    for (u32 index = 0; index != LogLineCount(); ++index)
        count += LogLine(index, line) && std::strstr(line.c_str(), "is skipped, because the item [1234]");
    return count;
}

template <typename Owner>
void skips_a_missing_item(Owner& owner, const char* name)
{
    for (const u16 type : {GE_OWNERSHIP_TAKE, GE_TRADE_BUY, GE_OWNERSHIP_REJECT, GE_TRADE_SELL})
    {
        if (std::is_same_v<Owner, CCar> && (type == GE_TRADE_BUY || type == GE_TRADE_SELL))
            continue; // A car does not trade.
        ClearLog();
        NET_Packet packet;
        packet.write_start();
        packet.read_start();
        packet.w_u16(missing_item);
        packet.w_u8(1); // the item is destroyed next, as when the owner goes offline
        owner.Owner::OnEvent(packet, type);
        require(skipped_events() == 1, name);
    }
}

struct Launcher : CRocketLauncher
{
    using CRocketLauncher::m_launched_rockets;
    using CRocketLauncher::m_rockets;
};

void a_launcher_releases_the_launched_rocket()
{
    CCustomRocket& rocket = *xr_new<CCustomRocket>();
    CCustomRocket& other = *xr_new<CCustomRocket>();
    rocket.setID(5);
    g_pGameLevel->Objects.net_Register(&rocket);

    // The launcher keeps a launched rocket in the first list too, until the event.
    for (const bool in_both_lists : {false, true})
    {
        Launcher launcher;
        if (in_both_lists)
            launcher.m_rockets.push_back(&rocket);
        launcher.m_rockets.push_back(&other);
        launcher.m_launched_rockets.push_back(&rocket);
        rocket.m_bLaunched = false;
        launcher.DetachRocket(rocket.ID(), true);
        require(rocket.m_bLaunched && launcher.m_launched_rockets.empty(), "the rocket was not launched");
        require(!other.m_bLaunched && launcher.m_rockets.size() == 1 && launcher.m_rockets[0] == &other,
            "another rocket was launched");
    }
}
} // namespace ownership_event_tests

int OwnershipEventTests(int, char**)
{
    using namespace ownership_event_tests;

    Core._initialize("ownership_events", nullptr, FALSE);
    g_pGameLevel = &unconstructed<CLevel>();

    skips_a_missing_item(unconstructed<CAI_Trader>(), "the trader did not skip the event");
    skips_a_missing_item(unconstructed<CCar>(), "the car did not skip the event");
    CInventoryBox& box = unconstructed<CInventoryBox>();
    new (&box.m_items) xr_vector<u16>();
    box.m_items.push_back(7);
    skips_a_missing_item(box, "the box did not skip the event");
    require(box.m_items.size() == 1 && box.m_items[0] == 7, "the box has lost another item");

    g_ai_space = xr_new<CAI_Space>(); // for the place of a rocket
    a_launcher_releases_the_launched_rocket();

    std::puts("ownership events: ok");
    std::fflush(stdout);
    std::_Exit(EXIT_SUCCESS);
}
