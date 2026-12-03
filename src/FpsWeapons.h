#pragma once
#include "Engine.h"

namespace fps_weapons {
extern dk2ml::Fn<int(void*, void*)> aiShoot;
extern dk2ml::Fn<bool(void*, const engine::Vec3*, const engine::Vec3*, float, float, const void*)> firearmFire;
extern dk2ml::Fn<void(void*, bool)> firearmGuard;
bool IsEquippedFirearm(const void* actor, const void* weapon);
extern dk2ml::Enum aiWaiting;
bool Validate(const DK2ML_API& api);
void Reset();
bool ToggleSingleFire();
bool EquipSlot(void* actor, bool secondary);
void AimAt(engine::Vec3 point);
void Update(void* actor, const DK2ML_API& api, bool diagnostics);
void AlignNativeShot(DK2ML_Regs* regs);
struct GrenadeInfo {
    const char* name = nullptr;
    const char* image = nullptr;
    int remaining = 0;
    uint32_t capacity = 0;
};
int NextGrenade(void* actor, int current);
GrenadeInfo DescribeGrenade(void* actor, int slot);
}
