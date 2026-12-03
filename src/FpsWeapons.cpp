#include "FpsWeapons.h"
#include "MovementEngine.h"
#include <cmath>
#include <algorithm>
#include <initializer_list>

namespace fps_weapons {
using engine::Vec3;
using namespace dk2ml;
Fn<int(void*, void*)> aiShoot{"?Human_TryShootingFirearm@AI@@YA?AW4eShootResult@1@PEAVHuman_Server@@AEAUsFirearmTarget@1@@Z"};
Fn<bool(void*, const Vec3*, const Vec3*, float, float, const void*)> firearmFire{"?Fire@Firearm@@QEAA_NAEBVVector3@@0MMAEBUsFirearmShoot@@@Z"};
Fn<void(void*, bool)> firearmGuard{"?Guard@Firearm@@QEAAX_N@Z", Optional};
Enum aiWaiting{"AI::eShootResult", "WAITING"};

namespace {
struct Shot {
    float distance, radius, accuracyAdd, critAdd, critMultiplier, rateAdd, customRate, suppression;
    int coverReduction;
    bool ignoreArmor, noAISound;
};
Field<void*> equipped{"Human_Server", "m_pEquippedItem"};
Field<std::byte> inventory{"Human_Server", "m_inventory"};
Field<void*> equipment{"Inventory_Server", "m_equipment"};
Field<int> quantity{"Equipment", "m_quantity"};
Field<std::byte> equipmentName{"Equipment_Template", "name"};
Field<const char*> nameString{"HashedString", "m_pString"};
Field<const char*> equipmentImage{"Equipment_Template", "guiImage"};
Field<uint32_t> capacity{"Equipment_Template", "quantity"};
Enum grenade{"EquipmentType::eType", "GRENADE"}, inventoryCount{"Inventory::eType", "NUM_VALUES"};
Field<const void*> itemTemplate{"Equipment", "m_pTemplate"};
Field<int> type{"Equipment_Template", "type"}, state{"Equipment", "m_state"},
           reloadMode{"Human_Server::sCommand", "i2"};
Fn<void(void*)> readyAim{"?CmdFirearmReadyAim@Human_Server@@QEAAXXZ", Optional},
                readyFirearm{"?ReadyAim@Firearm@@QEAAXXZ", Optional};
Fn<bool(void*, const Shot*)> shoot{"?CmdFirearmShoot@Human_Server@@QEAA_NAEBUsFirearmShoot@@@Z"};
Fn<void*(void*, int, void*, void*)> enqueue{"?CreateQueueCommand@Human_Server@@AEAAPEAUsCommand@1@W4eHumanCommand@@P81@EAA_NAEAU21@@Z2@Z"};
Fn<bool(void*, void*)> reload{"?ProcessCmdFirearmReload@Human_Server@@AEAA_NAEAUsCommand@1@@Z"};
Fn<bool(void*, void*)> equipItem{"?ProcessCmdItemEquip@Human_Server@@AEAA_NAEAUsCommand@1@@Z"};
Fn<void*(void*, int)> pendingCommand{"?TryFindQueuedCommand@Human_Server@@AEAAPEAUsCommand@1@W4eHumanCommand@@@Z"};
Field<int> equipSlot{"Human_Server::sCommand", "inventoryItem"};
Enum equipCommand{"eHumanCommand", "HUMAN_CMD_EQUIP_ITEM"},
     primarySlot{"Inventory::eType", "PRIMARY_WEAPON"}, secondarySlot{"Inventory::eType", "SECONDARY_WEAPON"};
Fn<bool(void*)> ignored{"?ActionDummy@ActionWP_Server@@IEAA_NXZ"};
Enum firearm{"EquipmentType::eType", "FIREARM"}, guarded{"eEquipmentState", "FIREARM_STATE_GUARDED"},
     ready{"eEquipmentState", "FIREARM_STATE_READIED"}, reloadCommand{"eHumanCommand", "HUMAN_CMD_FIREARM_RELOAD"};

Vec3 target{}, shotHeading{};
bool hasTarget = false, fireArmed = false, reloadArmed = false;
bool singleFire = false;
void* directingWeapon = nullptr;
ULONGLONG nextReload = 0, nextLog = 0;
template<typename T>
bool Fits(const DK2ML_API& api, const char* name, const Field<T>& field) {
    const auto size = api.GetTypeSize(name);
    return field.Offset() >= 0 && size >= sizeof(T) &&
           static_cast<size_t>(field.Offset()) <= size - sizeof(T) && field.Offset() % alignof(T) == 0;
}

bool Down(int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; }

const void* GrenadeInSlot(void* actor, int slot) {
    if (!actor || slot <= 0 || slot >= inventoryCount.Get()) return nullptr;
    auto* const* slots = &equipment(&inventory(actor));
    const auto* item = slots[slot];
    const auto* definition = item ? itemTemplate(item) : nullptr;
    return definition && type(definition) == grenade.Get() ? item : nullptr;
}
}

bool Validate(const DK2ML_API& api) {
    constexpr const char* shot = "sFirearmShoot";
    if (!Fits(api,"Human_Server",equipped) || !Fits(api,"Equipment",itemTemplate) ||
        !Fits(api,"Human_Server",inventory) ||
        !Fits(api,"Equipment",quantity) || !Fits(api,"Equipment_Template",capacity) ||
        !Fits(api,"Equipment_Template",equipmentName) || !Fits(api,"Equipment_Template",equipmentImage) ||
        !Fits(api,"HashedString",nameString) ||
        equipmentName.Offset() + api.GetTypeSize("HashedString") > api.GetTypeSize("Equipment_Template") ||
        !Fits(api,"Inventory_Server",equipment) || equipment.Offset() != 0 ||
        inventoryCount.Get() != 27 || api.GetTypeSize("Inventory_Server") != 27 * sizeof(void*) ||
        static_cast<size_t>(inventory.Offset()) + api.GetTypeSize("Inventory_Server") > api.GetTypeSize("Human_Server") ||
        !Fits(api,"Equipment_Template",type) || !Fits(api,"Equipment",state) ||
        !Fits(api,"Human_Server::sCommand",reloadMode) || !Fits(api,"Human_Server::sCommand",equipSlot) ||
        api.GetTypeSize(shot) != sizeof(Shot) ||
        api.GetFieldOffset(shot,"targetDist") != offsetof(Shot,distance) ||
        api.GetFieldOffset(shot,"critChanceMul") != offsetof(Shot,critMultiplier) ||
        api.GetFieldOffset(shot,"suppressionScale") != offsetof(Shot,suppression) ||
        api.GetFieldOffset(shot,"noAISoundEvent") != offsetof(Shot,noAISound)) {
        api.Log("first person refused: invalid firearm or command layout");
        return false;
    }
    if (!(readyAim ? engine::ExecutableSymbol(readyAim.Address()) : engine::ExecutableSymbol(readyFirearm.Address()))) return false;
    if (firearmGuard && !engine::ExecutableSymbol(firearmGuard.Address())) return false;
    for (const void* fn : {aiShoot.Address(), firearmFire.Address(),
                           shoot.Address(), enqueue.Address(), reload.Address(), ignored.Address(),
                           equipItem.Address(), pendingCommand.Address()
                           }) {
        if (!engine::ExecutableSymbol(fn)) {
            api.Log("first person refused: invalid firearm function");
            return false;
        }
    }
    return true;
}

bool EquipSlot(void* actor, bool secondary) {
    if (!actor) return false;
    const int slot = static_cast<int>(secondary ? secondarySlot.Get() : primarySlot.Get());
    if (slot <= 0 || slot >= inventoryCount.Get()) return false;
    auto* item = (&equipment(&inventory(actor)))[slot];
    const auto* definition = item ? itemTemplate(item) : nullptr;
    if (!definition || type(definition) != firearm.Get() || item == equipped(actor)) return false;
    const int command = static_cast<int>(equipCommand.Get());
    if (pendingCommand(actor, command)) return false;
    auto* entry = enqueue(actor, command, equipItem.Address(), nullptr);
    if (!entry) return false;
    equipSlot(entry) = slot;
    fireArmed = false;
    return true;
}

bool IsEquippedFirearm(const void* actor, const void* weapon) {
    if (!actor || !weapon || equipped(actor) != weapon) return false;
    const auto* definition = itemTemplate(weapon);
    return definition && type(definition) == firearm.Get();
}

void Reset() { hasTarget = fireArmed = reloadArmed = false; }

bool ToggleSingleFire() {
    singleFire = !singleFire;
    fireArmed = !Down(VK_LBUTTON);
    return singleFire;
}
void AimAt(Vec3 point) { target = point; hasTarget = engine::Finite(point); }

int NextGrenade(void* actor, int current) {
    const int slots = static_cast<int>(inventoryCount.Get());
    for (int offset = 1; offset < slots; ++offset) {
        const int slot = (current + offset) % slots;
        const auto* item = GrenadeInSlot(actor, slot);
        if (item && quantity(item) > 0) return slot;
    }
    return 0;
}

GrenadeInfo DescribeGrenade(void* actor, int slot) {
    const auto* item = GrenadeInSlot(actor, slot);
    if (!item) return {};
    const auto* definition = itemTemplate(item);
    return {nameString(&equipmentName(definition)), equipmentImage(definition), quantity(item), capacity(definition)};
}

void Update(void* actor, const DK2ML_API& api, bool diagnostics) {
    if (!movement_engine::MayMove() || !hasTarget) {
        return;
    }
    if (Down('G')) return;
    const bool trigger = Down(VK_LBUTTON), reloadPressed = Down('R');
    if (!trigger) fireArmed = true;
    if (!reloadPressed) reloadArmed = true;
    auto* weapon = equipped(actor);
    const auto* definition = weapon ? itemTemplate(weapon) : nullptr;
    if (!definition || type(definition) != firearm.Get()) return;
    const int current = state(weapon);
    const auto now = GetTickCount64();

    if (reloadPressed && reloadArmed) {
        reloadArmed = false;
        if (now >= nextReload && (current == ready.Get() || current == guarded.Get())) {
            if (auto* command = enqueue(actor, static_cast<int>(reloadCommand.Get()), reload.Address(), ignored.Address())) {
                reloadMode(command) = 0;
                nextReload = now + 750;
                if (diagnostics) api.Log("native reload queued: operator=%u", engine::entityId(actor));
            }
        }
        return;
    }
    if (current == guarded.Get()) {
        if (readyAim) readyAim(actor);
        else readyFirearm(weapon);
        return;
    }
    if (!trigger || !fireArmed || reloadPressed || current != ready.Get()) return;
    const Vec3 origin = engine::origin(actor);
    const float distance = std::hypot(target.x - origin.x, target.z - origin.z);
    if (!std::isfinite(distance)) return;
    Shot parameters{};
    parameters.distance = distance;
    parameters.critMultiplier = 1;
    parameters.suppression = 1;
    directingWeapon = weapon;
    const bool accepted = shoot(actor, &parameters);
    directingWeapon = nullptr;
    // A single-fire press authorizes one native shot at the weapon's normal cadence.
    if (accepted && singleFire) fireArmed = false;
    if (accepted && diagnostics && now >= nextLog) {
        nextLog = now + 350;
        api.Log("native shot accepted: operator=%u crosshair target=(%.3f,%.3f,%.3f)",
                engine::entityId(actor), target.x, target.y, target.z);
    }
}

void AlignNativeShot(DK2ML_Regs* regs) {
    if (!directingWeapon || dk2ml::Arg<void*>(regs, 0) != directingWeapon) return;
    const auto* nativeOrigin = dk2ml::Arg<const Vec3*>(regs, 1);
    if (!nativeOrigin || !engine::Finite(*nativeOrigin)) return;
    Vec3 delta{target.x - nativeOrigin->x, target.y - nativeOrigin->y, target.z - nativeOrigin->z};
    const float length = std::hypot(delta.x, delta.y, delta.z);
    if (!std::isfinite(length) || length < 0.04f) return;
    shotHeading = {delta.x / length, delta.y / length, delta.z / length};
    dk2ml::SetArg(regs, 2, static_cast<const Vec3*>(&shotHeading));
}
}
