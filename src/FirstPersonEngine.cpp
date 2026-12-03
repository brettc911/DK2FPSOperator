#include "FirstPersonEngine.h"
#include "MovementEngine.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>

namespace first_person_engine {
using engine::Vec3;
dk2ml::Fn<void(void*, int)> humanUpdate{"?Update@Human_Server@@UEAAXH@Z"},
                           clientHumanUpdate{"?Update@Human_Client@@UEAAXH@Z"};
dk2ml::Fn<void(const void*, void*)> writeHumanState{
    "?Net_SerializeStateWrite@Human_Server@@UEBAXAEAVBitPacker@@@Z"};
dk2ml::Fn<void(void*, const void*)> receiveHumanState{
    "?OnNewStateReceived@Human_Client@@AEAAXAEBUsHumanState@@@Z", dk2ml::Optional};
dk2ml::Fn<void*(void*, const char*, int, float, bool)> setPrimaryAnimation{
    "?SetPrimaryAnimation@Human_Client@@AEAAPEAUsRunningAnimation@KHM@@PEBDHM_N@Z"};
dk2ml::Fn<void(void*, const Vec3*)> setForward{"?SetForward@Entity_Common@@QEAAXAEBVVector3@@@Z"};

namespace {
constexpr float radians = 0.01745329252f;
alignas(16) thread_local std::array<std::byte, 164> locomotionState{};
thread_local bool locomotionStateInUse = false;
dk2ml::Field<Vec3> moveDirection{"sHumanState", "moveDir", dk2ml::Optional};
dk2ml::Field<float> moveSpeed{"sHumanState", "moveSpeed", dk2ml::Optional};
dk2ml::Field<bool> sprinting{"sHumanState", "sprinting", dk2ml::Optional};
std::array<dk2ml::Field<Vec3>, 4> poseInputs{
    dk2ml::Field<Vec3>{"Human_Client", "m_sourceAimDirection"},
    dk2ml::Field<Vec3>{"Human_Client", "m_targetAimDirection"},
    dk2ml::Field<Vec3>{"Human_Client", "m_sourceHeadDirection"},
    dk2ml::Field<Vec3>{"Human_Client", "m_targetHeadDirection"}
};
struct PoseOverride {
    void* actor = nullptr;
    std::array<Vec3, 4> original{};
};
thread_local PoseOverride pose;
dk2ml::Field<std::byte> serverAim{"Human_Server", "m_aimDirection"},
                       serverHead{"Human_Server", "m_headDirection"};
dk2ml::Field<Vec3> interpolatedDirection{"DirectionInterpolator", "current"};

struct Ray {
    Vec3 origin, unitDir;
    float distance;
    uint32_t flags, ignoreEntity;
    void* filterCallback;
    void* filterUserData;
};

struct Hit {
    float distance;
    void* entity;
    Vec3 position, normal;
    bool blocking, initialOverlap;
};

dk2ml::Field<uint32_t> collisionIndex{"Entity_Common", "m_collisionEntityIndex"};
dk2ml::Field<float> health{"Entity_Common", "m_health"};
dk2ml::Field<void*> collisionWorld{"GameCommon", "m_pCollisionWorld"};
dk2ml::Fn<bool(const void*, const Ray*, Hit*)> raycast{
    "?RaycastClosestHit@CollisionWorld@@QEBA_NAEBUsRaycastParams@1@AEAUsRaycastResult@1@@Z"};
dk2ml::Enum world{"eCollisionFlags", "COL_WORLD"}, solid{"eCollisionFlags", "COL_SOLID"};

bool FieldAt(const DK2ML_API& api, const char* type, const char* name, size_t nativeOffset) {
    const int offset = api.GetFieldOffset(type, name);
    return offset >= 0 && static_cast<size_t>(offset) == nativeOffset;
}

template<typename T>
bool FitsLocomotionState(const dk2ml::Field<T>& field) {
    const int offset = field.Offset();
    return offset >= 0 && offset % alignof(T) == 0 &&
        static_cast<size_t>(offset) <= locomotionState.size() - sizeof(T);
}
}

bool Validate(const DK2ML_API& api) {
    if (movement_engine::DirectSupported() &&
        (!engine::ExecutableSymbol(receiveHumanState.Address()) ||
         api.GetTypeSize("sHumanState") != locomotionState.size() ||
         !FitsLocomotionState(moveDirection) || !FitsLocomotionState(moveSpeed) || !FitsLocomotionState(sprinting))) {
        api.Log("first person refused: invalid direct locomotion animation binding");
        return false;
    }
    constexpr auto rayType = "CollisionWorld::sRaycastParams";
    constexpr auto hitType = "CollisionWorld::sRaycastResult";
    const int collisionOffset = collisionWorld.Offset();
    const auto commonSize = api.GetTypeSize("GameCommon");
    const int entityIndexOffset = collisionIndex.Offset();
    const auto clientHumanSize = api.GetTypeSize("Human_Client");
    const size_t lagSize = api.GetTypeSize("DirectionInterpolator");
    const size_t serverSize = api.GetTypeSize("Human_Server");
    const auto serverInterpolatorFits = [&](const auto& field) {
        return field.Offset() >= 0 && field.Offset() % alignof(Vec3) == 0 &&
            serverSize >= lagSize && static_cast<size_t>(field.Offset()) <= serverSize - lagSize;
    };
    if (!engine::ExecutableSymbol(writeHumanState.Address()) || lagSize < sizeof(Vec3) ||
        interpolatedDirection.Offset() < 0 || interpolatedDirection.Offset() % alignof(Vec3) != 0 ||
        static_cast<size_t>(interpolatedDirection.Offset()) > lagSize - sizeof(Vec3) ||
        !serverInterpolatorFits(serverAim) || !serverInterpolatorFits(serverHead)) {
        api.Log("first person refused: invalid shared aim binding");
        return false;
    }
    const bool clientPoseValid = engine::ExecutableSymbol(clientHumanUpdate.Address()) &&
        engine::ExecutableSymbol(setPrimaryAnimation.Address()) &&
        std::all_of(poseInputs.begin(), poseInputs.end(), [&](const auto& field) {
            const int offset = field.Offset();
            return offset >= 0 && clientHumanSize >= sizeof(Vec3) &&
                static_cast<size_t>(offset) <= clientHumanSize - sizeof(Vec3) && offset % alignof(Vec3) == 0;
        });
    const bool valid = clientPoseValid && entityIndexOffset >= 0 &&
        static_cast<size_t>(entityIndexOffset) + sizeof(uint32_t) <= api.GetTypeSize("Entity_Common") &&
        entityIndexOffset % alignof(uint32_t) == 0 && collisionOffset >= 0 && static_cast<size_t>(collisionOffset) + sizeof(void*) <= commonSize &&
        collisionOffset % alignof(void*) == 0 &&
        api.GetTypeSize(rayType) == sizeof(Ray) && api.GetTypeSize(hitType) == sizeof(Hit) &&
        FieldAt(api, rayType, "origin", offsetof(Ray, origin)) &&
        FieldAt(api, rayType, "unitDir", offsetof(Ray, unitDir)) &&
        FieldAt(api, rayType, "distance", offsetof(Ray, distance)) &&
        FieldAt(api, rayType, "flags", offsetof(Ray, flags)) &&
        FieldAt(api, rayType, "ignoreEntity", offsetof(Ray, ignoreEntity)) &&
        FieldAt(api, rayType, "pFilterCallback", offsetof(Ray, filterCallback)) &&
        FieldAt(api, rayType, "pFilterUserData", offsetof(Ray, filterUserData)) &&
        FieldAt(api, hitType, "distance", offsetof(Hit, distance)) &&
        FieldAt(api, hitType, "pEntity", offsetof(Hit, entity)) &&
        FieldAt(api, hitType, "position", offsetof(Hit, position)) &&
        FieldAt(api, hitType, "normal", offsetof(Hit, normal)) &&
        FieldAt(api, hitType, "bBlocking", offsetof(Hit, blocking)) &&
        FieldAt(api, hitType, "hadInitialOverlap", offsetof(Hit, initialOverlap)) &&
        engine::ExecutableSymbol(humanUpdate.Address()) && engine::ExecutableSymbol(setForward.Address()) &&
        engine::ExecutableSymbol(raycast.Address());
    if (!valid) api.Log("first person refused: facing or collision binding failed validation");
    return valid;
}

Vec3 HorizontalHeading(float yaw) {
    return {-std::sin(yaw * radians), 0, -std::cos(yaw * radians)};
}

const void* BeginLocomotionState(const void* state, Vec3 direction, float speed, bool sprint) {
    if (!state || locomotionStateInUse) return nullptr;
    auto* copy = locomotionState.data();
    std::memcpy(copy, state, locomotionState.size());
    moveDirection(copy) = direction;
    moveSpeed(copy) = speed;
    sprinting(copy) = sprint || sprinting(copy);
    locomotionStateInUse = true;
    return copy;
}

void EndLocomotionState() { locomotionStateInUse = false; }

void BeginSharedAim(void* actor, float yaw, DK2ML_Regs& regs) {
    auto& aim = interpolatedDirection(&serverAim(actor));
    auto& head = interpolatedDirection(&serverHead(actor));
    const Vec3 saved[]{aim, head};
    static_assert(sizeof(saved) <= sizeof(regs.scratch) - sizeof(regs.scratch[0]));
    std::memcpy(&regs.scratch[1], saved, sizeof(saved));
    regs.scratch[0] = reinterpret_cast<uintptr_t>(actor);
    aim = head = HorizontalHeading(yaw);
}

void EndSharedAim(const DK2ML_Regs& regs) {
    auto* actor = reinterpret_cast<void*>(regs.scratch[0]);
    if (!actor) return;
    Vec3 saved[2]{};
    std::memcpy(saved, &regs.scratch[1], sizeof(saved));
    interpolatedDirection(&serverAim(actor)) = saved[0];
    interpolatedDirection(&serverHead(actor)) = saved[1];
}

bool BeginClientPose(void* actor, float yaw, float pitch) {
    if (pose.actor) return false;
    const Vec3 heading = HorizontalHeading(yaw);
    const float pitchRadians = pitch * radians;
    const float horizontal = std::cos(pitchRadians);
    const Vec3 aim{heading.x * horizontal, std::sin(pitchRadians), heading.z * horizontal};
    pose.actor = actor;
    for (size_t i = 0; i < poseInputs.size(); ++i) {
        auto& value = poseInputs[i](actor);
        pose.original[i] = value;
        value = aim;
    }
    return true;
}

void EndClientPose() {
    if (!pose.actor) return;
    for (size_t i = 0; i < poseInputs.size(); ++i) poseInputs[i](pose.actor) = pose.original[i];
    pose.actor = nullptr;
}

bool IsAlive(const void* actor) {
    return actor && std::isfinite(health(actor)) && health(actor) > 0;
}

void ApplyFacing(void* actor, const Vec3& heading) {
    const auto current = engine::forward(actor);
    const float horizontalAgreement = current.x * heading.x + current.z * heading.z;
    if (!engine::Finite(current) || horizontalAgreement < 0.999998f || std::abs(current.y) > 0.001f)
        setForward(actor, &heading);
}

namespace {
Vec3 PointAlong(Vec3 start, Vec3 direction, float distance) {
    return {start.x + direction.x * distance, start.y + direction.y * distance, start.z + direction.z * distance};
}

struct RayScene {
    const void* world = nullptr;
    uint32_t ignoredIndex = UINT32_MAX;
};

RayScene SelectScene(void* client, const void* actor) {
    if (const auto* scene = collisionWorld(client)) return {scene, collisionIndex(actor)};
    const auto* server = movement_engine::ServerGame();
    if (!server) return {};
    const auto* scene = collisionWorld(server);
    const auto* serverActor = scene ? movement_engine::FindServerActor(engine::entityId(actor)) : nullptr;
    // The ignore field selects a slot in this world's collision table, not a gameplay entity ID.
    return serverActor ? RayScene{scene, collisionIndex(serverActor)} : RayScene{};
}

bool Cast(RayScene scene, Vec3 start, Vec3 direction, float distance, Hit& hit) {
    const Ray params{start, direction, distance, static_cast<uint32_t>(world.Get() | solid.Get()),
                     scene.ignoredIndex, nullptr, nullptr};
    return raycast(scene.world, &params, &hit);
}
}
Clearance ClearForwardDistance(void* client, const void* actor, const Vec3& eye,
                               const Vec3& direction, float requested) {
    if (requested <= 0) return {0, "disabled"};
    const auto scene = SelectScene(client, actor);
    constexpr float margin = 0.06f;
    if (scene.world) {
        Hit hit{};
        if (!Cast(scene, eye, direction, requested + margin, hit)) return {requested, "ray clear"};
        if (!hit.initialOverlap && std::isfinite(hit.distance))
            return {std::clamp(hit.distance - margin, 0.0f, requested), "ray hit"};
    }
    // Some game states lack the client collision scene, and the eye ray may start in geometry.
    // Walkability can still rule out crossing a wall in the horizontal map.
    const auto* server = movement_engine::ServerGame();
    for (float clearance = requested; clearance >= 0.04f; clearance -= 0.04f) {
        const Vec3 candidate = PointAlong(eye, direction, clearance + margin);
        if (movement_engine::ClearPlanarStep(server, eye, candidate))
            return {clearance, scene.world ? "overlap/map clear" : "no scene/map clear"};
    }
    return {0, scene.world ? "overlap/map blocked" : "no scene/map blocked"};
}

Vec3 CrosshairTarget(void* client, const void* actor, Vec3 eye, Vec3 direction) {
    constexpr float range = 80.0f;
    const auto scene = SelectScene(client, actor);
    Hit hit{};
    if (scene.world && Cast(scene, eye, direction, range, hit) &&
        !hit.initialOverlap && hit.distance > 0.04f && engine::Finite(hit.position)) return hit.position;
    return PointAlong(eye, direction, range);
}

Vec3 WallSlide(void* client, const void* actor, Vec3 origin, Vec3 direction) {
    if (!client || !actor) return direction;
    const auto scene = SelectScene(client, actor);
    if (!scene.world) return direction;
    origin.y += 0.65f;
    Vec3 result = direction;
    // The center probe can start inside a collider at contact. Sample from behind
    // the last safe position and on either side of the intended travel line.
    for (const float offset : {0.0f, -0.18f, 0.18f}) {
        const Vec3 probe{origin.x - direction.x * 0.24f - direction.z * offset, origin.y,
                         origin.z - direction.z * 0.24f + direction.x * offset};
        Hit hit{};
        if (!Cast(scene, probe, direction, 0.59f, hit) ||
            hit.initialOverlap || !engine::Finite(hit.normal)) continue;
        const float horizontal = std::hypot(hit.normal.x, hit.normal.z);
        if (horizontal < 0.65f) continue;
        const float nx = hit.normal.x / horizontal, nz = hit.normal.z / horizontal;
        const float inward = result.x * nx + result.z * nz;
        if (inward < -0.015f) {
            result.x -= inward * nx;
            result.z -= inward * nz;
        }
    }
    return result;
}
}
