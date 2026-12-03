#pragma once
#include "Engine.h"

namespace grenade_visuals {
extern dk2ml::Fn<bool(void*)> capturedDrag;
bool Validate(const DK2ML_API& api);
bool NativeTargeting();
bool Start(const void* actor, int slot, engine::Vec3 point, int waypointIndex);
int Slot(uint32_t ownerId);
void RestoreOwner(void* actor);
int DetonatePlantedCharges();
}
