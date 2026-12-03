#pragma once
#include "Engine.h"

namespace first_person_engine {
extern dk2ml::Fn<void(void*, int)> humanUpdate, clientHumanUpdate;
extern dk2ml::Fn<void(const void*, void*)> writeHumanState;
extern dk2ml::Fn<void(void*, const void*)> receiveHumanState;
extern dk2ml::Fn<void*(void*, const char*, int, float, bool)> setPrimaryAnimation;
const void* BeginLocomotionState(const void* state, engine::Vec3 direction, float speed, bool sprint);
void EndLocomotionState();
void BeginSharedAim(void* actor, float yaw, DK2ML_Regs& regs);
void EndSharedAim(const DK2ML_Regs& regs);
extern dk2ml::Fn<void(void*, const engine::Vec3*)> setForward;

bool Validate(const DK2ML_API& api);
engine::Vec3 HorizontalHeading(float yaw);
bool IsAlive(const void* actor);
void ApplyFacing(void* actor, const engine::Vec3& heading);
bool BeginClientPose(void* actor, float yaw, float pitch);
void EndClientPose();
struct Clearance {
    float distance;
    const char* reason;
};
Clearance ClearForwardDistance(void* client, const void* actor, const engine::Vec3& eye,
                               const engine::Vec3& direction, float requested);
engine::Vec3 CrosshairTarget(void* client, const void* actor, engine::Vec3 eye, engine::Vec3 direction);
engine::Vec3 WallSlide(void* client, const void* actor, engine::Vec3 origin, engine::Vec3 direction);
}
