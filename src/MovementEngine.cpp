#include "MovementEngine.h"
#include <cmath>
#include <cstring>
#include <cstddef>
#include <initializer_list>

namespace movement_engine {
using namespace dk2ml;
using engine::Vec3;

Fn<void(void*)> keyboardEvents{"?CheckKeyboardEvents@GameInput@@AEAAXXZ"};
Fn<void(void*, int)> cameraControls{"?UpdateCameraControls@GameInput@@AEAAXH@Z"};
Fn<bool(void*, const Vec3*, float, int, Vec3*)> advance{"?AdvanceAlongPath@Waypoints@@QEAA_NVVector3@@MHAEAV2@@Z"};
Fn<void(void*, int)> directTick{"?UpdateWaypointsMove@Human_Server@@AEAAXH@Z", Optional};

namespace {
struct Vec2 { float x, z; };
Fn<bool(const void*, Vec2, Vec2, uint32_t, Vec2*)> trace{
    "?TraceLine@Pathfinder@@QEBA_NVVector2@@0IAEAV2@@Z"};
Fn<bool(const void*, Vec2, uint32_t)> clearPoint{"?IsPointClear@Pathfinder@@QEBA_NVVector2@@I@Z"};
Field<void*> pathfinder{"GameCommon", "m_pPathfinder"};
Enum movementBlock{"eCollisionFlags", "COL_MOVEMENT_BLOCK"}, damageArea{"eCollisionFlags", "COL_DAMAGE_AREA"};

struct alignas(4) ActionRecord { std::array<std::byte, 84> data{}; };
Field<int> traversalType{"sActionWP", "type"};
Field<int> traversalIndex{"sActionWP", "wpIndex"};
Enum jumpObstacle{"eActionType", "ACTION_JUMP_OVER_OBSTACLE"},
     jumpWindow{"eActionType", "ACTION_JUMP_THROUGH_WINDOW"};
Global<void*> server{"g_pGameServer"};
Global<bool> keys{"?m_keys@Keyboard@@0PA_NA"}, keysThisFrame{"?m_keysThisFrame@Keyboard@@0PA_NA"};
Fn<void*(void*, uint32_t)> clientActor{"??$GetEntity@VHuman_Client@@@GameClient@@QEAAPEAVHuman_Client@@I@Z"},
                          serverActor{"??$GetEntity@VHuman_Server@@@GameServer@@QEAAPEAVHuman_Server@@I@Z"};
Fn<bool(const void*)> paused{"?IsGamePaused@GameServer@@QEBA_NXZ"};
Fn<void(void*, const void*, float, float, int&, int&, ActionRecord*, int, int&)> add{
    "?AddToPath@Path@@QEAAXPEBVHuman_Client@@MMAEAH1PEAUsActionWP@@H1@Z"};
Fn<void(void*, int, float, float, bool)> remove{"?DeletePathFromIndexOnward@Human_Client@@QEAAXHMM_N@Z"};
Fn<void(void*, const void*, int, int, int, const ActionRecord*, bool)> notify{
    "?NotifyServerOfPathModification@Human_Client@@AEAAXAEBVWaypoints@@HHHPEBUsActionWP@@_N@Z"};

Field<std::byte> path{"Human_Client", "m_path"}, clientWaypoints{"Path", "m_waypoints"},
                 serverWaypoints{"Human_Server", "m_waypoints"}, points{"Waypoints", "m_vPoints"};
Field<int> capacity{"List<Vector3>", "m_size"}, count{"List<Vector3>", "m_elements"}, cursor{"Waypoints", "m_iCurrentIndex"},
           editMode{"Human_Client", "m_pathEditMode"};
Field<const Vec3*> data{"List<Vector3>", "m_list"};
Field<bool> controllable{"Human_Client", "m_isControlable"};
Field<float> health{"Entity_Common", "m_health"};
Enum noEdit{"Human_Client::ePathEditMode", "PATHEDIT_NONE"};
Field<bool> atAction{"Human_Server", "m_onActionWaypoint", Optional},
            loopable{"Waypoints", "m_bLoopable", Optional};
Field<int> waitTime{"Waypoints", "m_waitTime", Optional};
Field<Vec3> waypointDirection{"Waypoints", "m_vCurrentDirection", Optional};
Field<float> nativeMoveSpeed{"Human_Server", "m_moveSpeed", Optional};
Field<uint32_t> nativeMoveFlags{"Human_Server", "m_moveFlags", Optional};
Field<std::byte> serverActions{"Human_Server", "m_actionWaypoints", Optional};
Field<void**> actionEntries{"List<ActionWP_Server *>", "m_list", Optional};
Field<int> actionEntriesCount{"List<ActionWP_Server *>", "m_elements", Optional};
Field<bool> actionStarted{"ActionWP_Server", "m_actionStarted", Optional};
Field<std::byte> actionRecord{"ActionWP_Server", "m_action", Optional};
Field<int> actionState{"sActionWP", "state"};
Enum throwGrenadeAction{"eActionType", "ACTION_THROW_GRENADE"};
Enum standFlag{"Human_Server::eMoveFlags", "MOVEFLAG_STAND", Optional};
Field<bool> clientCrouched{"Human_Client", "m_isCrouched"};
Fn<void(void*, bool)> queueCrouch{"?CmdQueueCrouch@Human_Server@@QEAAX_N@Z"};
Enum crouchFlag{"Human_Server::eMoveFlags", "MOVEFLAG_CROUCHED"};
Enum sprintFlag{"Human_Server::eMoveFlags", "MOVEFLAG_SPRINTING", Optional};
struct PointParams { uint16_t waitMin, waitMax; float waitChance, radius; };
template<typename T> struct NativeList {
    int capacity;
    T* data;
    int size;
    bool userMemory;
};
Field<NativeList<Vec3>> directPoints{"Waypoints", "m_vPoints", Optional};
Field<NativeList<PointParams>> directParams{"Waypoints", "m_vParams", Optional};
struct DirectStep {
    void* waypoints = nullptr;
    std::array<std::byte, 88> saved{};
    std::array<Vec3, 2> pointBuffer{};
    std::array<PointParams, 2> parameterBuffer{};
    void* releaseActor = nullptr;
    uint32_t savedStand = 0;
    bool throwing = false;
};
thread_local DirectStep step;
struct SnapshotMovement {
    void* actor = nullptr;
    NativeList<Vec3> points{};
    std::array<Vec3, 2> pointsForSnapshot{};
    float speed = 0;
    uint32_t flags = 0;
};
thread_local SnapshotMovement snapshot;
bool directSupported = false;

// The character key slots use ASCII. Mask both letter cases for stock bindings.
Enum shift{"eKeyCodes", "KEY_SHIFT"}, leftShift{"eKeyCodes", "KEY_LSHIFT"}, rightShift{"eKeyCodes", "KEY_RSHIFT"};
Enum ctrl{"eKeyCodes", "KEY_CONTROL"}, leftCtrl{"eKeyCodes", "KEY_LCONTROL"}, rightCtrl{"eKeyCodes", "KEY_RCONTROL"};
std::array<unsigned, 34> MovementKeys() {
    return {'W', 'A', 'S', 'D', 'R', 'Y', 'E', 'G', 'w', 'a', 's', 'd', 'r', 'y', 'e', 'g', '[', ']',
            '1', '2', 'B', 'b', 'N', 'n', 'C', 'c', 'Z', 'z',
            static_cast<unsigned>(shift.Get()), static_cast<unsigned>(leftShift.Get()), static_cast<unsigned>(rightShift.Get()),
            static_cast<unsigned>(ctrl.Get()), static_cast<unsigned>(leftCtrl.Get()), static_cast<unsigned>(rightCtrl.Get())};
}

template<typename T>
bool Fits(const DK2ML_API& api, const char* name, const Field<T>& field, size_t width = sizeof(T)) {
    const size_t size = api.GetTypeSize(name);
    return field.Offset() >= 0 && width > 0 && width <= size &&
           static_cast<size_t>(field.Offset()) <= size - width &&
           static_cast<size_t>(field.Offset()) % alignof(T) == 0;
}

void* ClientWaypoints(const void* actor) {
    return const_cast<std::byte*>(&clientWaypoints(&path(actor)));
}
const void* Points(const void* actor) { return &points(ClientWaypoints(actor)); }
}

bool Validate(const DK2ML_API& api) {
    const auto waypointSize = api.GetTypeSize("Waypoints");
    const bool layout = api.GetTypeSize("sActionWP") == sizeof(ActionRecord) &&
        Fits(api,"Human_Client",clientCrouched) && Fits(api,"Human_Server",nativeMoveFlags) &&
        crouchFlag.Get() == 32 && engine::ExecutableSymbol(queueCrouch.Address()) &&
        Fits(api, "sActionWP", traversalType) && Fits(api, "sActionWP", traversalIndex) &&
        ctrl.Get() >= 0 && ctrl.Get() <= 255 && leftCtrl.Get() >= 0 && leftCtrl.Get() <= 255 &&
        rightCtrl.Get() >= 0 && rightCtrl.Get() <= 255 &&
        Fits(api, "Human_Client", path, api.GetTypeSize("Path")) &&
        Fits(api, "Path", clientWaypoints, waypointSize) &&
        Fits(api, "Human_Server", serverWaypoints, waypointSize) &&
        Fits(api, "Waypoints", points, api.GetTypeSize("List<Vector3>")) &&
        Fits(api, "Waypoints", cursor) && Fits(api, "List<Vector3>", count) && Fits(api, "List<Vector3>", capacity) && Fits(api, "List<Vector3>", data) &&
        Fits(api, "Human_Client", editMode) && Fits(api, "Human_Client", controllable) &&
        Fits(api, "Entity_Common", health) && Fits(api, "GameCommon", pathfinder);
    if (!layout || shift.Get() < 0 || shift.Get() > 255 || leftShift.Get() < 0 || leftShift.Get() > 255 ||
        rightShift.Get() < 0 || rightShift.Get() > 255) {
        api.Log("movement refused: invalid route layout");
        return false;
    }
    for (const void* target : {keyboardEvents.Address(), cameraControls.Address(), advance.Address(),
                               clientActor.Address(), serverActor.Address(), paused.Address(),
                               add.Address(), remove.Address(), notify.Address(), trace.Address(), clearPoint.Address()}) {
        if (!engine::ExecutableSymbol(target)) {
            api.Log("movement refused: engine function outside executable sections");
            return false;
        }
    }
    auto listFits = [&](const char* name, size_t size, size_t cap, size_t ptr, size_t n, size_t own) {
        return api.GetTypeSize(name) == size &&
            api.GetFieldOffset(name, "m_size") == static_cast<int>(cap) &&
            api.GetFieldOffset(name, "m_list") == static_cast<int>(ptr) &&
            api.GetFieldOffset(name, "m_elements") == static_cast<int>(n) &&
            api.GetFieldOffset(name, "m_bUserMemory") == static_cast<int>(own);
    };
    using Points = NativeList<Vec3>;
    using Params = NativeList<PointParams>;
    directSupported = directTick && engine::ExecutableSymbol(directTick.Address()) &&
        waypointSize == step.saved.size() && api.GetTypeSize("Waypoints::sPointParams") == sizeof(PointParams) &&
        Fits(api,"Human_Server",atAction) && Fits(api,"Human_Server",nativeMoveSpeed) &&
        Fits(api,"Human_Server",nativeMoveFlags) && sprintFlag.Get() == 64 && Fits(api,"Waypoints",loopable) &&
        Fits(api,"Human_Server",serverActions,24) && api.GetTypeSize("List<ActionWP_Server *>") == 24 &&
        Fits(api,"List<ActionWP_Server *>",actionEntries) && Fits(api,"List<ActionWP_Server *>",actionEntriesCount) &&
        Fits(api,"ActionWP_Server",actionStarted) && Fits(api,"ActionWP_Server",actionRecord,sizeof(ActionRecord)) &&
        Fits(api,"sActionWP",actionState) && standFlag.Get() == 1 &&
        Fits(api,"Waypoints",waitTime) && Fits(api,"Waypoints",waypointDirection) &&
        Fits(api,"Waypoints",directPoints) && Fits(api,"Waypoints",directParams) &&
        listFits("List<Vector3>", sizeof(Points), offsetof(Points,capacity), offsetof(Points,data),
                 offsetof(Points,size), offsetof(Points,userMemory)) &&
        listFits("List<Waypoints::sPointParams>", sizeof(Params), offsetof(Params,capacity), offsetof(Params,data),
                 offsetof(Params,size), offsetof(Params,userMemory));
    api.Log("movement backend: %s", directSupported ? "native per-tick movement" : "stock route commands");
    return true;
}

bool DirectSupported() { return directSupported; }

// The stock throw waypoint queues a stand command, the throw, weapon
// re-equip, and a resume command. Permit locomotion during that sequence.
bool ThrowOwnsAction(void* actor) {
    if (!directSupported || !actor) return false;
    const auto* list = &serverActions(actor);
    auto* entries = actionEntries(list);
    const int entryCount = actionEntriesCount(list);
    if (entryCount <= 0 || entryCount > 1024 || !entries) return false;
    bool throwing = false;
    for (int i = 0; i < entryCount; ++i) {
        auto* entry = entries[i];
        if (!entry || !actionStarted(entry)) continue;
        const auto* record = &actionRecord(entry);
        if (traversalType(record) != throwGrenadeAction.Get()) return false;
        throwing |= actionState(record) >= 1;
    }
    return throwing;
}

bool BeginDirectStep(void* actor, Vec3 direction) {
    if (!directSupported || step.waypoints || !actor) return false;
    const bool throwing = ThrowOwnsAction(actor);
    if (atAction(actor) && !throwing) return false;
    const auto start = engine::origin(actor);
    if (!engine::Finite(start) || !engine::Finite(direction)) return false;
    auto* route = &serverWaypoints(actor);
    std::memcpy(step.saved.data(), route, step.saved.size());
    const bool moving = std::hypot(direction.x, direction.z) >= 0.1f;
    step.pointBuffer = {start, Vec3{start.x + direction.x * 0.6f, start.y, start.z + direction.z * 0.6f}};
    directPoints(route) = {2, step.pointBuffer.data(), moving ? 2 : 0, true};
    directParams(route) = {2, step.parameterBuffer.data(), moving ? 2 : 0, true};
    cursor(route) = moving ? 1 : 0;
    waypointDirection(route) = direction;
    waitTime(route) = 0;
    loopable(route) = false;
    step.waypoints = route;
    step.throwing = moving && throwing;
    if (step.throwing) {
        step.releaseActor = actor;
        const auto mask = static_cast<uint32_t>(standFlag.Get());
        step.savedStand = nativeMoveFlags(actor) & mask;
        nativeMoveFlags(actor) &= ~mask;
    }
    return true;
}

bool DirectStepDuringThrow() { return step.throwing; }

void EndDirectStep() {
    if (!step.waypoints) return;
    std::memcpy(step.waypoints, step.saved.data(), step.saved.size());
    step.waypoints = nullptr;
    step.throwing = false;
    if (step.releaseActor) {
        const auto mask = static_cast<uint32_t>(standFlag.Get());
        auto& flags = nativeMoveFlags(step.releaseActor);
        flags = (flags & ~mask) | step.savedStand;
        step.releaseActor = nullptr;
    }
}

void BeginSnapshotMovement(void* actor, float speed, bool sprint) {
    if (!directSupported || snapshot.actor || atAction(actor)) return;
    auto* route = &serverWaypoints(actor);
    auto& list = directPoints(route);
    const int index = cursor(route);
    if (index < 0 || (index >= list.size && index >= static_cast<int>(snapshot.pointsForSnapshot.size()))) return;
    snapshot.actor = actor;
    snapshot.points = list;
    snapshot.speed = nativeMoveSpeed(actor);
    snapshot.flags = nativeMoveFlags(actor);
    nativeMoveSpeed(actor) = speed;
    if (sprint) nativeMoveFlags(actor) |= static_cast<uint32_t>(sprintFlag.Get());
    if (index >= list.size) {
        snapshot.pointsForSnapshot.fill(engine::origin(actor));
        list = {static_cast<int>(snapshot.pointsForSnapshot.size()), snapshot.pointsForSnapshot.data(), index + 1, true};
    }
}

void EndSnapshotMovement() {
    if (!snapshot.actor) return;
    directPoints(&serverWaypoints(snapshot.actor)) = snapshot.points;
    nativeMoveSpeed(snapshot.actor) = snapshot.speed;
    nativeMoveFlags(snapshot.actor) = snapshot.flags;
    snapshot.actor = nullptr;
}

bool Available() { return *server != nullptr; }
bool MayMove() { return Available() && !paused(*server); }
bool IsCrouched(const void* actor) { return actor && clientCrouched(actor); }

void ToggleCrouch(void* actor) {
    if (!actor || !MayMove()) return;
    const auto mask = static_cast<uint32_t>(crouchFlag.Get());
    queueCrouch(actor, (nativeMoveFlags(actor) & mask) == 0);
}

bool CanEdit(const void* actor) {
    return actor && controllable(actor) && std::isfinite(health(actor)) && health(actor) > 0 &&
           editMode(actor) == noEdit.Get();
}

void* FindActor(void* client, uint32_t id) { return client ? clientActor(client, id) : nullptr; }
void* FindServerActor(uint32_t id) { return *server ? serverActor(*server, id) : nullptr; }

void* ServerWaypoints(uint32_t actorId) {
    auto* actor = FindServerActor(actorId);
    return actor ? &serverWaypoints(actor) : nullptr;
}

Route ReadRoute(const void* actor) {
    const auto* list = Points(actor);
    const int n = count(list);
    const auto* vertices = data(list);
    if (n <= 0 || n > capacity(list) || !vertices) return {};
    // The cursor changes during ordinary advancement. Fingerprint the path contents instead.
    uint64_t signature = 14695981039346656037ull;
    const auto* bytes = reinterpret_cast<const unsigned char*>(vertices);
    for (size_t i = 0; i < static_cast<size_t>(n) * sizeof(Vec3); ++i)
        signature = (signature ^ bytes[i]) * 1099511628211ull;
    return {n, cursor(ClientWaypoints(actor)), vertices[n - 1], signature};
}

void ClearRoute(void* actor) {
    if (!CanEdit(actor) || ReadRoute(actor).count <= 1) return;
    const Vec3 here = engine::origin(actor);
    if (engine::Finite(here)) remove(actor, 0, here.x, here.z, false);
}

PathResult Submit(void* actor, float x, float z, float directionX, float directionZ) {
    if (!CanEdit(actor) || !std::isfinite(x) || !std::isfinite(z)) return PathResult::Invalid;
    const Route prior = ReadRoute(actor);
    std::array<ActionRecord, 32> actions{};
    int first = 0, changed = 0, actionCount = 0;
    add(&path(actor), actor, x, z, first, changed, actions.data(), static_cast<int>(actions.size()), actionCount);
    const Route result = ReadRoute(actor);
    if (actionCount != 0) {
        ClearRoute(actor);
        return PathResult::ActionRequired;
    }
    if (changed <= 0) {
        if (result.signature != prior.signature) {
            ClearRoute(actor);
            return PathResult::Invalid;
        }
        return PathResult::Blocked;
    }
    if (first < 0 || first > result.count || changed > result.count - first || result.count < 2 ||
        !engine::Finite(result.end)) {
        ClearRoute(actor);
        return PathResult::Invalid;
    }
    // Refuse newly appended waypoints that turn around a barrier instead of moving along the input.
    const Vec3 anchor = prior.count > 1 ? prior.end : engine::origin(actor);
    const auto* vertices = data(Points(actor));
    for (int i = first > 0 ? first : 1; i < result.count; ++i) {
        const float dx = vertices[i].x - anchor.x, dz = vertices[i].z - anchor.z;
        const float along = dx * directionX + dz * directionZ;
        const float lateral = dx * directionZ - dz * directionX;
        if (!engine::Finite(vertices[i]) || along < -0.08f || std::abs(lateral) > 0.24f) {
            ClearRoute(actor);
            return PathResult::Blocked;
        }
    }
    notify(actor, ClientWaypoints(actor), first, changed, 0, nullptr, false);
    return PathResult::Submitted;
}

bool TryVault(void* actor, Vec3 heading) {
    if (!MayMove() || !CanEdit(actor) || !engine::Finite(heading)) return false;
    const auto start = engine::origin(actor);
    if (!engine::Finite(start)) return false;
    const auto prior = ReadRoute(actor);
    if (prior.count > 1 && prior.cursor < prior.count &&
        (prior.cursor < prior.count - 1 || std::hypot(prior.end.x - start.x, prior.end.z - start.z) > 0.15f))
        return false;
    if (prior.count > 1) ClearRoute(actor);
    for (const float reach : {1.5f, 2.2f, 2.8f}) {
        std::array<ActionRecord, 32> actions{};
        int first = 0, changed = 0, actionCount = 0;
        add(&path(actor), actor, start.x + heading.x * reach, start.z + heading.z * reach,
            first, changed, actions.data(), static_cast<int>(actions.size()), actionCount);
        const auto route = ReadRoute(actor);
        if (actionCount == 1 && first >= 0 && first < route.count &&
            changed > 0 && changed <= route.count - first) {
            const int type = traversalType(&actions[0]);
            const int index = traversalIndex(&actions[0]);
            if ((type == jumpObstacle.Get() || type == jumpWindow.Get()) && index >= 0 && index < route.count) {
                const auto landing = data(Points(actor))[index];
                const float dx = landing.x - start.x, dz = landing.z - start.z;
                if (engine::Finite(landing) && std::hypot(dx, dz) <= 2.8f &&
                    dx * heading.x + dz * heading.z >= 0 &&
                    std::abs(dx * heading.z - dz * heading.x) <= 0.8f) {
                    notify(actor, ClientWaypoints(actor), first, changed, 1, actions.data(), false);
                    return true;
                }
            }
        }
        if (route.count > 1) ClearRoute(actor);
    }
    return false;
}

const void* ServerGame() { return *server; }

bool ClearPlanarStep(const void* game, Vec3 from, Vec3 to) {
    const auto* map = game ? pathfinder(game) : nullptr;
    if (!map) return false;
    const auto mask = static_cast<uint32_t>(movementBlock.Get() | damageArea.Get());
    const Vec2 start{from.x, from.z}, end{to.x, to.z};
    Vec2 obstruction{};
    return clearPoint(map, end, mask) && !trace(map, start, end, mask, &obstruction);
}

void MaskMovementKeys(uint64_t* saved) {
    const auto controls = MovementKeys();
    bool* const states[]{keys.Address(), keysThisFrame.Address()};
    for (size_t i = 0; i < std::size(states); ++i) {
        saved[i] = 0;
        for (size_t bit = 0; bit < controls.size(); ++bit) {
            const unsigned key = controls[bit];
            saved[i] |= static_cast<uint64_t>(states[i][key]) << bit;
            states[i][key] = false;
        }
    }
}

void RestoreMovementKeys(const uint64_t* saved) {
    const auto controls = MovementKeys();
    bool* const states[]{keys.Address(), keysThisFrame.Address()};
    for (size_t i = 0; i < std::size(states); ++i) {
        for (size_t bit = 0; bit < controls.size(); ++bit)
            states[i][controls[bit]] = ((saved[i] >> bit) & 1u) != 0;
    }
}
}
