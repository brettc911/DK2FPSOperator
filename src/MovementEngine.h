#pragma once
#include "Engine.h"

namespace movement_engine {
struct Route {
    int count = 0;
    int cursor = 0;
    engine::Vec3 end{};
    uint64_t signature = 0;
};

enum class PathResult { Submitted, Blocked, ActionRequired, Invalid };

extern dk2ml::Fn<void(void*)> keyboardEvents;
extern dk2ml::Fn<void(void*, int)> cameraControls;
extern dk2ml::Fn<bool(void*, const engine::Vec3*, float, int, engine::Vec3*)> advance;
extern dk2ml::Fn<void(void*, int)> directTick;
bool DirectSupported();
bool BeginDirectStep(void* serverActor, engine::Vec3 direction);
bool DirectStepDuringThrow();
bool ThrowOwnsAction(void* actor);
void EndDirectStep();
void BeginSnapshotMovement(void* actor, float speed, bool sprint);
void EndSnapshotMovement();

bool Validate(const DK2ML_API& api);
bool Available();
bool MayMove();
bool CanEdit(const void* actor);
bool IsCrouched(const void* actor);
void ToggleCrouch(void* serverActor);
void* FindActor(void* client, uint32_t id);
void* FindServerActor(uint32_t id);
void* ServerWaypoints(uint32_t actorId);
Route ReadRoute(const void* actor);
void ClearRoute(void* actor);
PathResult Submit(void* actor, float x, float z, float directionX, float directionZ);
bool TryVault(void* actor, engine::Vec3 heading);
bool ClearPlanarStep(const void* game, engine::Vec3 from, engine::Vec3 to);
const void* ServerGame();
void MaskMovementKeys(uint64_t* saved);
void RestoreMovementKeys(const uint64_t* saved);
}
