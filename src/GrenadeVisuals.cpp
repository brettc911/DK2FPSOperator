#include "GrenadeVisuals.h"

namespace grenade_visuals {
using namespace dk2ml;
using engine::Vec3;
Fn<bool(void*)> capturedDrag{"?Captured_GrenadeTargetDrag@GameInput@@AEAA_NXZ", Optional};

namespace {
Global<void*> potential{"?s_potential@ActionWP_Client@@2PEAV1@EA"}, input{"g_pGameInput"};
Fn<bool(void*, const void*, Vec3*, int)> prepare{"?UpdatePotentialActionWaypoint@GameInput@@QEAA_NPEBVEntity_Client@@VVector3@@H@Z"};
Fn<void(void*, int, int, uint32_t)> change{"?OnChangeAction@ActionWP_Client@@QEAAXW4eActionType@@W4eType@Inventory@@I@Z"};
Fn<void(void*)> requestCreation{"?RequestActionWaypointCreation@ActionWP_Client@@QEAAXXZ", Optional};
Fn<void(void*, void*)> select{"?ChangeSelection@GameInput@@QEAAXPEAVEntity_Client@@@Z"};
Fn<void(void*)> detonate{"?DetonateExplosives@ActionWP_Client@@IEAAXXZ", Optional};
constexpr const char* linkType = "LinkedList<ActionWP_Client>";
Global<std::byte> actionList{"?typeList@ActionWP_Client@@2V?$LinkedList@VActionWP_Client@@@@A"};
Field<std::byte> link{"ActionWP_Client", "linkType"}, action{"ActionWP_Client", "m_action"};
Field<void*> linkHead{linkType, "head"}, linkNext{linkType, "next"};
Field<void*> marker{"ActionWP_Client", "m_pGrenadeTarget"};
Field<int> actionType{"sActionWP", "type"}, actionSlot{"sActionWP", "inventoryItem"};
Field<uint32_t> actionOwner{"sActionWP", "ownerId"};
Field<bool> nativeCapture{"GameInput", "m_grenadeTargetRequested"};
Field<int> inputState{"GameInput", "m_state"};
Field<uint32_t> selectedId{"GameInput", "m_selectedEntityId"};
Enum grenadeDrag{"GameInput::eInputState", "STATE_CAPTURED_GRENADE_TARGET_DRAG"};
Enum throwAction{"eActionType", "ACTION_THROW_GRENADE"};
Enum waitingForDetonation{"eActionType", "ACTION_WAITING_FOR_DETONATION"};

template<typename T>
bool Fits(const DK2ML_API& api, const char* name, const Field<T>& field, size_t width = sizeof(T)) {
    const auto size = api.GetTypeSize(name);
    return field.Offset() >= 0 && width > 0 && width <= size &&
        static_cast<size_t>(field.Offset()) <= size - width && field.Offset() % alignof(T) == 0;
}

void* SelectedWaypoint(uint32_t ownerId) {
    if (!NativeTargeting()) return nullptr;
    const auto id = selectedId(*input);
    const auto matches = [&](void* waypoint) {
        const auto* record = &action(waypoint);
        const auto* target = marker(waypoint);
        return target && engine::entityId(target) == id &&
            actionOwner(record) == ownerId && actionType(record) == throwAction.Get();
    };
    if (*potential && matches(*potential)) return *potential;
    auto* head = linkHead(actionList.Address());
    if (!head) return nullptr;
    unsigned visited = 0;
    for (auto* node = linkNext(head); node && node != head && visited++ < 4096; node = linkNext(node)) {
        auto* waypoint = static_cast<std::byte*>(node) - link.Offset();
        if (matches(waypoint)) return waypoint;
    }
    return nullptr;
}
}

bool Validate(const DK2ML_API& api) {
    return Fits(api,"ActionWP_Client",action,api.GetTypeSize("sActionWP")) &&
        Fits(api,"ActionWP_Client",marker) &&
        Fits(api,"ActionWP_Client",link,api.GetTypeSize(linkType)) &&
        Fits(api,linkType,linkHead) && Fits(api,linkType,linkNext) &&
        Fits(api,"sActionWP",actionType) && Fits(api,"sActionWP",actionSlot) &&
        Fits(api,"sActionWP",actionOwner) &&
        (!detonate || engine::ExecutableSymbol(detonate.Address())) &&
        Fits(api,"GameInput",nativeCapture) && Fits(api,"GameInput",inputState) &&
        Fits(api,"GameInput",selectedId) && engine::ExecutableSymbol(prepare.Address()) &&
        engine::ExecutableSymbol(change.Address()) && engine::ExecutableSymbol(select.Address()) &&
        (!capturedDrag || engine::ExecutableSymbol(capturedDrag.Address())) &&
        (!requestCreation || engine::ExecutableSymbol(requestCreation.Address()));
}

int DetonatePlantedCharges() {
    if (!detonate) return -1;
    auto* head = linkHead(actionList.Address());
    if (!head) return 0;
    int requested = 0;
    unsigned visited = 0;
    for (auto* node = linkNext(head); node && node != head && visited++ < 4096; node = linkNext(node)) {
        auto* waypoint = static_cast<std::byte*>(node) - link.Offset();
        const auto* record = &action(waypoint);
        if (actionType(record) == waitingForDetonation.Get()) {
            detonate(waypoint);
            ++requested;
        }
    }
    return requested;
}

bool NativeTargeting() {
    return *input && (nativeCapture(*input) || inputState(*input) == grenadeDrag.Get());
}

bool Start(const void* actor, int slot, Vec3 point, int waypointIndex) {
    if (!actor || slot <= 0 || !requestCreation || !*input || !*potential ||
        NativeTargeting() || !engine::Finite(point)) return false;
    auto* waypoint = *potential;
    prepare(*input, actor, &point, waypointIndex);
    if (*potential != waypoint || actionOwner(&action(waypoint)) != engine::entityId(actor) ||
        marker(waypoint)) return false;
    change(waypoint, static_cast<int>(throwAction.Get()), slot, 0);
    requestCreation(waypoint);
    return true;
}

int Slot(uint32_t ownerId) {
    const auto* waypoint = SelectedWaypoint(ownerId);
    return waypoint ? actionSlot(&action(waypoint)) : 0;
}

void RestoreOwner(void* actor) {
    if (*input && actor) select(*input, actor);
}
}
