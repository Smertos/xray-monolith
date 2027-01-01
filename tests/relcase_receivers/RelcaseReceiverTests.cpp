// Verifies that IgnoresNetRelcase skips only CGameObject subclasses whose
// net_Relcase is guaranteed to do nothing, and that CObjectList::notify_relcase
// notifies every receiver, callback, and HUD once per destroyed object.
#include "pch_script.h"

#include "Actor.h"
#include "GameObject.h"
#include "Weapon.h"
#include "WeaponAmmo.h"
#include "ai/stalker/ai_stalker.h"
#include "ai/trader/ai_trader.h"
#include "inventory_item_object.h"
#include "object_client.h"
#include "script_zone.h"
#include "xrEngine/CustomHUD.h"
#include "xrEngine/xr_object.h"
#include "xrEngine/xr_object_list.h"

#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>

namespace relcase_receiver_tests
{
void require(bool condition, const char* message)
{
    if (condition)
        return;
    std::fprintf(stderr, "FAIL: %s\n", message);
    std::fflush(stderr);
    std::_Exit(EXIT_FAILURE);
}

class ProtectedRelcase : public CGameObject
{
protected:
    void net_Relcase(CObject*) override {}
};

struct ExtraRelcaseBase
{
    void net_Relcase(CObject*) {}
};

class AmbiguousRelcase : public CGameObject, public ExtraRelcaseBase
{
};

static_assert(IgnoresNetRelcase<CWeaponAmmo>);
static_assert(IgnoresNetRelcase<CInventoryItemObject>);
static_assert(!IgnoresNetRelcase<CAI_Stalker>);
static_assert(!IgnoresNetRelcase<CActor>);
static_assert(!IgnoresNetRelcase<CWeapon>);
static_assert(!IgnoresNetRelcase<CScriptZone>);
static_assert(!IgnoresNetRelcase<CAI_Trader>);
static_assert(!IgnoresNetRelcase<ProtectedRelcase>);
static_assert(!IgnoresNetRelcase<AmbiguousRelcase>);
static_assert(!IgnoresNetRelcase<CObject>);
static_assert(!IgnoresNetRelcase<int>);

class TestObject final : public CObject
{
public:
    void net_Relcase(CObject* object) override { received.push_back(object); }
    std::vector<CObject*> received;
};

class TestHud final : public CCustomHUD
{
public:
    void OnScreenResolutionChanged() override {}
    void OnDisconnected() override {}
    void OnConnected() override {}
    void RenderActiveItemUI() override {}
    void RenderCamAttachedUI() override {}
    bool RenderActiveItemUIQuery() override { return false; }
    bool RenderCamAttachedUIQuery() override { return false; }
    void Render_R1_Attachment_UI() override {}
    void net_Relcase(CObject* object) override { received.push_back(object); }
    std::vector<CObject*> received;
};

template <auto Active, auto Sleeping, auto Queue>
struct ObjectListAccess
{
    friend void add_active(CObjectList& list, CObject* object) { (list.*Active).push_back(object); }
    friend void add_sleeping(CObjectList& list, CObject* object) { (list.*Sleeping).push_back(object); }
    friend void clear_all(CObjectList& list)
    {
        (list.*Active).clear();
        (list.*Sleeping).clear();
        (list.*Queue).clear();
    }
};
void add_active(CObjectList& list, CObject* object);
void add_sleeping(CObjectList& list, CObject* object);
void clear_all(CObjectList& list);
template struct ObjectListAccess<&CObjectList::objects_active, &CObjectList::objects_sleeping,
    &CObjectList::destroy_queue>;

void list_notifies_only_receivers()
{
    TestHud hud;
    auto list = std::make_unique<CObjectList>();
    // CObject::~CObject calls ::Render->model_Delete even without a visual, so
    // leave the test objects alive until _Exit instead of creating a renderer.
    TestObject* active_receiver = xr_new<TestObject>();
    TestObject* active_ignored = xr_new<TestObject>();
    active_ignored->set_ignores_net_relcase();
    TestObject* sleeping_receiver = xr_new<TestObject>();
    TestObject* sleeping_ignored = xr_new<TestObject>();
    sleeping_ignored->set_ignores_net_relcase();
    TestObject* doomed_one = xr_new<TestObject>();
    TestObject* doomed_two = xr_new<TestObject>();
    add_active(*list, active_receiver);
    add_active(*list, active_ignored);
    add_sleeping(*list, sleeping_receiver);
    add_sleeping(*list, sleeping_ignored);

    std::vector<CObject*> cb1_seen;
    std::vector<CObject*> cb2_seen;
    struct Callback
    {
        std::vector<CObject*>* seen;
        void on_relcase(CObject* object) { seen->push_back(object); }
    } listener1{&cb1_seen}, listener2{&cb2_seen};
    int id1 = 0;
    int id2 = 0;
    list->relcase_register(CObjectList::RELCASE_CALLBACK(&listener1, &Callback::on_relcase), &id1);
    list->relcase_register(CObjectList::RELCASE_CALLBACK(&listener2, &Callback::on_relcase), &id2);

    list->register_object_to_destroy(doomed_one);
    list->register_object_to_destroy(doomed_two);
    list->notify_relcase();

    require(active_receiver->received.size() == 2 && active_receiver->received[0] == doomed_two &&
            active_receiver->received[1] == doomed_one,
        "active receiver missed net_Relcase");
    require(sleeping_receiver->received.size() == 2 && sleeping_receiver->received[0] == doomed_two &&
            sleeping_receiver->received[1] == doomed_one,
        "sleeping receiver missed net_Relcase");
    require(active_ignored->received.empty(), "ignored active object received net_Relcase");
    require(sleeping_ignored->received.empty(), "ignored sleeping object received net_Relcase");
    require(cb1_seen.size() == 2 && cb2_seen.size() == 2, "relcase callbacks missed an object");
    require(hud.received.size() == 2 && hud.received[0] == doomed_one &&
            hud.received[1] == doomed_two,
        "hud should receive net_Relcase once per destroyed object");

    list->relcase_unregister(&id2);
    list->relcase_unregister(&id1);
    clear_all(*list);
}
} // namespace relcase_receiver_tests

int RelcaseReceiverTests(int, char**)
{
    Core._initialize("relcase_receivers", nullptr, FALSE);
    relcase_receiver_tests::list_notifies_only_receivers();
    std::puts("relcase receivers: ok");
    std::fflush(stdout);
    std::_Exit(EXIT_SUCCESS);
}
