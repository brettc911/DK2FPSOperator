#include "Movement.h"
#include "FirstPersonEngine.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace {
bool Down(int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; }

const char* Describe(movement_engine::PathResult result) {
    switch (result) {
    case movement_engine::PathResult::Submitted: return "submitted";
    case movement_engine::PathResult::Blocked: return "blocked";
    case movement_engine::PathResult::ActionRequired: return "native interaction required";
    case movement_engine::PathResult::Invalid: return "invalid route";
    }
    return "unknown";
}
}

void Movement::Configure(const DK2ML_API& api, float speed, float sprint, bool diagnostics) {
    api_ = &api;
    thread_ = GetCurrentThreadId();
    speed_ = speed;
    sprint_ = sprint;
    diagnostics_ = diagnostics;
}

bool Movement::OwnsRoute(const void* actor) const {
    if (!ownsRoute_ || !movement_engine::CanEdit(actor)) return false;
    const auto current = movement_engine::ReadRoute(actor);
    return current.count == route_.count && current.signature == route_.signature;
}

void Movement::Forget() {
    ownsRoute_ = false;
    owner_ = nullptr;
    id_ = 0;
    nextOrder_ = 0;
    nextLog_ = 0;
    scaled_ = false;
    sprinting_ = false;
    directActive_ = false;
    locomotionSpeed_ = 0;
    blockedTicks_ = 0;
    nextStepLog_ = 0;
    intentX_ = intentZ_ = 0;
    armed_ = false;
}

void Movement::Suspend(void* client, const char* reason, bool resumeHeldInput) {
    if (owner_ && owner_ == client) {
        auto* actor = movement_engine::FindActor(client, id_);
        if (OwnsRoute(actor)) {
            movement_engine::ClearRoute(actor);
            if (diagnostics_) api_->Log("movement stopped: %s (operator=%u)", reason, id_);
        } else if (ownsRoute_ && diagnostics_) {
            api_->Log("movement released: route changed externally (operator=%u)", id_);
        }
    }
    Forget();
    armed_ = resumeHeldInput;
}

void Movement::Tick(void* client, const void* actor, const engine::Matrix& view) {
    using namespace movement_engine;
    if (!MayMove() || !CanEdit(actor)) {
        const bool resumeHeldInput = MayMove() && DirectSupported() &&
            ThrowOwnsAction(actor ? FindServerActor(engine::entityId(actor)) : nullptr);
        Suspend(client, "paused, server unavailable, or stock path edit", resumeHeldInput);
        return;
    }

    const bool sprinting = Down(VK_SHIFT) && !IsCrouched(actor);
    if (sprinting != sprinting_ && diagnostics_) api_->Log("movement sprint: %s", sprinting ? "on" : "off");
    sprinting_ = sprinting;
    const bool w = Down('W'), a = Down('A'), s = Down('S'), d = Down('D');
    if (!(w || a || s || d)) {
        if (DirectSupported()) {
            intentX_ = intentZ_ = 0;
            armed_ = true;
            return;
        }
        if (owner_) Suspend(client, "WASD released");
        armed_ = true;
        return;
    }
    if (!armed_) return;
    float ahead = static_cast<float>(w - s), right = static_cast<float>(d - a);
    const float length = std::hypot(ahead, right);
    if (length == 0) {
        if (DirectSupported()) {
            intentX_ = intentZ_ = 0;
            return;
        }
        if (owner_) Suspend(client, "opposing movement keys");
        armed_ = true;
        return;
    }
    ahead /= length;
    right /= length;
    const uint32_t id = engine::entityId(actor);
    auto* target = FindActor(client, id);
    if (target != actor || !ServerWaypoints(id)) {
        Suspend(client, "authoritative operator unavailable");
        return;
    }

    const float forwardLength = std::hypot(view[8], view[10]);
    if (!std::isfinite(forwardLength) || forwardLength < 0.001f) {
        Suspend(client, "invalid view basis");
        return;
    }
    const float rawX = right * view[0] - ahead * view[8] / forwardLength;
    const float rawZ = right * view[2] - ahead * view[10] / forwardLength;
    inputAxes_[0] = {-ahead * view[8] / forwardLength, 0, -ahead * view[10] / forwardLength};
    inputAxes_[1] = {right * view[0], 0, right * view[2]};
    const auto here = engine::origin(actor);
    if (!engine::Finite(here)) {
        Suspend(client, "invalid operator origin");
        return;
    }
    const auto slide = first_person_engine::WallSlide(client, actor, here, {rawX, 0, rawZ});
    const float glide = std::hypot(slide.x, slide.z);
    if (DirectSupported()) {
        if (!directActive_ && diagnostics_) api_->Log("native per-tick movement started: operator=%u", id);
        owner_ = client;
        id_ = id;
        directActive_ = true;
        // Pick a single native clip sector at the diagonal boundary.
        animationAhead_ = ahead == 0 ? 0 : std::copysign(1.0f, ahead);
        animationRight_ = ahead == 0 ? right : 0;
        intentX_ = glide >= 0.12f ? slide.x : 0;
        intentZ_ = glide >= 0.12f ? slide.z : 0;
        return;
    }
    if (glide < 0.12f) {
        if (OwnsRoute(actor)) ClearRoute(target);
        ownsRoute_ = false;
        intentX_ = intentZ_ = 0;
        nextOrder_ = 0;
        return;
    }
    const float dx = slide.x / glide, dz = slide.z / glide;
    intentX_ = dx * glide;
    intentZ_ = dz * glide;

    if (ownsRoute_ && !OwnsRoute(actor)) {
        Suspend(client, "stock route changed");
        return;
    }
    const auto now = GetTickCount64();
    const bool first = !owner_;
    const bool turn = !first && ownsRoute_ && (dx * dx_ + dz * dz_) < 0.55f;
    if (!first && now < nextOrder_ && (!turn || nextOrder_ - now > 40)) return;

    auto route = ReadRoute(actor);
    if (first || turn) {
        if (first && route.count > 1 && diagnostics_)
            api_->Log("movement takes over stock route (operator=%u, waypoints=%d)", id, route.count);
        ClearRoute(target);
        route = ReadRoute(actor);
        if (route.count > 1) {
            Suspend(client, "stock route could not be replaced");
            return;
        }
        ownsRoute_ = false;
    }
    owner_ = client;
    id_ = id;
    dx_ = dx;
    dz_ = dz;
    nextOrder_ = now + (ownsRoute_ ? 65 : 85);
    const float lead = (route.end.x - here.x) * dx + (route.end.z - here.z) * dz;
    if (ownsRoute_ && route.cursor + 4 < route.count && lead > 0.70f) return;

    const float lookahead = std::clamp(speed_ * (sprinting_ ? sprint_ : 1.0f), 0.70f, 1.60f);
    const auto* game = ServerGame();
    PathResult result = PathResult::Blocked;
    for (const float reach : {lookahead, lookahead * 0.5f, 0.15f}) {
        engine::Vec3 endpoint{here.x + dx * reach, here.y, here.z + dz * reach};
        float routeX = dx, routeZ = dz;
        if (!ClearPlanarStep(game, here, endpoint)) {
            bool foundAxis = false;
            for (const auto axis : inputAxes_) {
                const float axisLength = std::hypot(axis.x, axis.z);
                if (axisLength < 0.1f || axisLength > 0.99f) continue;
                const engine::Vec3 along{here.x + axis.x * reach, here.y, here.z + axis.z * reach};
                if (!ClearPlanarStep(game, here, along)) continue;
                endpoint = along;
                routeX = axis.x / axisLength;
                routeZ = axis.z / axisLength;
                foundAxis = true;
                break;
            }
            if (!foundAxis) {
            const engine::Vec3 xOnly{endpoint.x, here.y, here.z}, zOnly{here.x, here.y, endpoint.z};
            const bool xClear = std::abs(dx) > 0.18f && ClearPlanarStep(game, here, xOnly);
            const bool zClear = std::abs(dz) > 0.18f && ClearPlanarStep(game, here, zOnly);
            if (xClear && (!zClear || std::abs(dx) >= std::abs(dz))) {
                endpoint = xOnly;
                routeX = std::copysign(1.0f, dx);
                routeZ = 0;
            } else if (zClear) {
                endpoint = zOnly;
                routeX = 0;
                routeZ = std::copysign(1.0f, dz);
            } else continue;
            }
        }
        // Extending behind the current endpoint can churn the native route at a wall.
        const float remaining = (endpoint.x - route.end.x) * routeX + (endpoint.z - route.end.z) * routeZ;
        if (ownsRoute_ && remaining < 0.05f) continue;
        result = Submit(target, endpoint.x, endpoint.z, routeX, routeZ);
        if (result == PathResult::Submitted || ownsRoute_ || result == PathResult::ActionRequired) break;
    }
    route_ = ReadRoute(actor);
    ownsRoute_ = route_.count > 1 && (result == PathResult::Submitted || ownsRoute_);
    if (diagnostics_ && (first || now >= nextLog_)) {
        nextLog_ = now + 1000;
        api_->Log("movement %s: operator=%u dir=(%.3f,%.3f) speed=%.2fx count=%d cursor=%d",
                  Describe(result), id, dx, dz, speed_, route_.count, route_.cursor);
    }
}

void Movement::ScaleAdvance(DK2ML_Regs* regs) {
    regs->scratch[0] = 0;
    if (GetCurrentThreadId() != thread_ || owner_ != *engine::client || (!ownsRoute_ && !directInProgress_)) return;
    auto* waypoints = dk2ml::Arg<void*>(regs, 0);
    if (!waypoints || waypoints != movement_engine::ServerWaypoints(id_)) return;
    if (!directInProgress_ && !OwnsRoute(movement_engine::FindActor(owner_, id_))) return;
    const float distance = dk2ml::Arg<float>(regs, 2);
    if (std::isfinite(distance) && distance > 0) {
        const auto* start = dk2ml::Arg<const engine::Vec3*>(regs, 1);
        if (!start) return;
        static_assert(sizeof(engine::Vec3) <= 2 * sizeof(uint64_t));
        std::memcpy(&regs->scratch[2], start, sizeof(*start));
        regs->scratch[0] = 1;
        regs->scratch[1] = reinterpret_cast<uintptr_t>(dk2ml::Arg<engine::Vec3*>(regs, 4));
        const float multiplier = speed_ * (sprinting_ ? sprint_ : 1.0f);
        dk2ml::SetArg(regs, 2, distance * multiplier);
        if (directInProgress_) regs->scratch[0] = 0;
        if (!scaled_ && diagnostics_)
            api_->Log("movement authoritative advance: operator=%u distance scale=%.2fx", id_, multiplier);
        scaled_ = true;
    }
}

bool Movement::BeginNativeTick(void* actor, int elapsedMs) {
    if (GetCurrentThreadId() != thread_ || !directActive_ || directInProgress_ ||
        owner_ != *engine::client || !actor || engine::entityId(actor) != id_ ||
        actor != movement_engine::FindServerActor(id_)) return false;
    engine::Vec3 direction{intentX_, 0, intentZ_};
    if (blockedTicks_ >= 2 && std::hypot(direction.x, direction.z) >= 0.12f) {
        const auto start = engine::origin(actor);
        const auto* game = movement_engine::ServerGame();
        // If the capsule could not advance, keep an aligned component with clearance.
        // Only use an axis the player is actually holding.
        for (const auto axis : inputAxes_) {
            const float length = std::hypot(axis.x, axis.z);
            if (length < 0.1f || length > 0.99f ||
                axis.x * direction.x + axis.z * direction.z <= 0.02f) continue;
            const auto candidate = first_person_engine::WallSlide(owner_, movement_engine::FindActor(owner_, id_), start,
                                                                  {axis.x / length, 0, axis.z / length});
            const engine::Vec3 point{start.x + candidate.x * 0.12f, start.y, start.z + candidate.z * 0.12f};
            if (std::hypot(candidate.x, candidate.z) < 0.1f ||
                !movement_engine::ClearPlanarStep(game, start, point)) continue;
            direction = {candidate.x * length, 0, candidate.z * length};
            break;
        }
    }
    directInProgress_ = movement_engine::BeginDirectStep(actor, direction);
    if (directInProgress_) {
        directActor_ = actor;
        directStart_ = engine::origin(actor);
        directElapsedMs_ = elapsedMs;
    }
    return directInProgress_;
}

void Movement::EndNativeTick() {
    const bool throwing = movement_engine::DirectStepDuringThrow();
    movement_engine::EndDirectStep();
    directInProgress_ = false;
    auto* actor = directActor_;
    directActor_ = nullptr;
    if (!actor || actor != movement_engine::FindServerActor(id_)) return;
    const auto actual = engine::origin(actor);
    const float displacement = std::hypot(actual.x - directStart_.x, actual.z - directStart_.z);
    if (displacement >= 0.0004f && std::isfinite(displacement) && directElapsedMs_ > 0) {
        const auto now = GetTickCount64();
        // Human_Server::m_moveSpeed and sHumanState::moveSpeed use world units per millisecond.
        const float speed = displacement / directElapsedMs_;
        const float blend = 1.0f - std::exp(-directElapsedMs_ / 85.0f);
        const bool fresh = locomotionSpeed_ == 0 || now - locomotionTime_ > 100;
        const engine::Vec3 direction{(actual.x - directStart_.x) / displacement, 0,
                                     (actual.z - directStart_.z) / displacement};
        const float dot = direction.x * locomotionDirection_.x + direction.z * locomotionDirection_.z;
        if (fresh || dot < 0.5f) locomotionDirection_ = direction;
        else {
            auto& heading = locomotionDirection_;
            heading.x += blend * (direction.x - heading.x);
            heading.z += blend * (direction.z - heading.z);
            const float length = std::hypot(heading.x, heading.z);
            heading.x /= length;
            heading.z /= length;
        }
        locomotionSpeed_ = fresh ? speed :
            locomotionSpeed_ + blend * (speed - locomotionSpeed_);
        locomotionTime_ = now;
    }
    if (std::hypot(intentX_, intentZ_) < 0.12f) blockedTicks_ = 0;
    else if (displacement < 0.0004f) blockedTicks_ = std::min(blockedTicks_ + 1, 8u);
    else if (blockedTicks_) --blockedTicks_;
    if (!diagnostics_) return;
    const auto now = GetTickCount64();
    if (now < nextStepLog_) return;
    nextStepLog_ = now + 500;
    api_->Log("native movement tick: operator=%u intent=(%.3f,%.3f) actual=(%.4f,%.4f) animation=(%.3f,%.3f) speed=%.3f grenade=%d",
              id_, intentX_, intentZ_, actual.x - directStart_.x, actual.z - directStart_.z,
              locomotionDirection_.x, locomotionDirection_.z, SnapshotSpeed(), throwing);
}

float Movement::SnapshotSpeed() const {
    const ULONGLONG sampleWindow = sprinting_ ? 180 : 100;
    if (!directActive_ || std::hypot(intentX_, intentZ_) < 0.12f ||
        GetTickCount64() - locomotionTime_ > sampleWindow) return 0;
    return locomotionSpeed_;
}

bool Movement::LocalLocomotion(const engine::Vec3& facing, engine::Vec3& direction, float& speed) const {
    if (!directActive_) return false;
    speed = SnapshotSpeed();
    direction = speed > 0 ? locomotionDirection_ : engine::Vec3{};
    const float horizontal = std::hypot(facing.x, facing.z);
    if (speed > 0 && std::isfinite(horizontal) && horizontal > 0.001f) {
        // Use the same forward basis as the native selector so wall-slide corrections
        // cannot push a held key across the next clip's angular boundary.
        direction = {(facing.x * animationAhead_ - facing.z * animationRight_) / horizontal, 0,
                     (facing.z * animationAhead_ + facing.x * animationRight_) / horizontal};
    }
    return true;
}
void Movement::SteerAdvance(DK2ML_Regs* regs) {
    if (!regs->scratch[0] || !regs->scratch[1] || !dk2ml::Result<bool>(regs)) return;
    engine::Vec3 start{};
    std::memcpy(&start, &regs->scratch[2], sizeof(start));
    auto& stop = *reinterpret_cast<engine::Vec3*>(regs->scratch[1]);
    if (!engine::Finite(start) || !engine::Finite(stop)) return;
    const float distance = std::hypot(stop.x - start.x, stop.z - start.z);
    if (distance <= 0.0001f) return;
    const auto* server = movement_engine::ServerGame();
    engine::Vec3 wanted{start.x + intentX_ * distance, stop.y, start.z + intentZ_ * distance};
    const char* decision = "straight";
    if (!movement_engine::ClearPlanarStep(server, start, wanted)) {
        for (const auto axis : inputAxes_) {
            const float length = std::hypot(axis.x, axis.z);
            if (length < 0.1f || length > 0.99f) continue;
            const engine::Vec3 along{start.x + axis.x * distance, stop.y, start.z + axis.z * distance};
            if (!movement_engine::ClearPlanarStep(server, start, along)) continue;
            stop = along;
            return;
        }
        const engine::Vec3 xOnly{wanted.x, stop.y, start.z}, zOnly{start.x, stop.y, wanted.z};
        const bool xClear = wanted.x != start.x && movement_engine::ClearPlanarStep(server, start, xOnly);
        const bool zClear = wanted.z != start.z && movement_engine::ClearPlanarStep(server, start, zOnly);
        if (xClear && (!zClear || std::abs(intentX_) >= std::abs(intentZ_))) wanted = xOnly;
        else if (zClear) wanted = zOnly;
        else {
            const float stockAlong = (stop.x - start.x) * intentX_ + (stop.z - start.z) * intentZ_;
            if (stockAlong >= 0.8f * distance) {
                wanted = stop;
                decision = "native clearance";
            } else {
                wanted = start;
                decision = "blocked";
            }
        }
        if (xClear || zClear) decision = "slide";
    }
    const auto now = GetTickCount64();
    if (diagnostics_ && now >= nextStepLog_) {
        nextStepLog_ = now + 700;
        api_->Log("movement steer %s: operator=%u intent=(%.3f,%.3f) stock=(%.3f,%.3f) applied=(%.3f,%.3f)",
                  decision, id_, intentX_, intentZ_, stop.x - start.x, stop.z - start.z,
                  wanted.x - start.x, wanted.z - start.z);
    }
    stop = wanted;
}
