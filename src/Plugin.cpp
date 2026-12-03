#include "Engine.h"
#include "MouseLook.h"
#include "Movement.h"
#include "FirstPersonEngine.h"
#include "FpsUi.h"
#include "FpsWeapons.h"
#include "GrenadeVisuals.h"
#include <algorithm>
#include <utility>
#include <cmath>

#include <cwchar>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>

DK2ML_PLUGIN_MANIFEST(3, "DK2FPSOperator", "0.3.31", "Operator Camera contributors", "", 114);

namespace {
using namespace engine;
const DK2ML_API* loader = nullptr;
MouseLook mouse;
Movement movement;
bool ready = false;
DWORD gameThread = 0;
std::wstring configPath;
dk2ml::Fn<void(void*, bool)> resumeMission{"?Resume@GameClient@@QEAAX_N@Z"};
dk2ml::Fn<void(void*, bool)> pauseMission{"?Pause@GameClient@@QEAAX_N@Z"};
dk2ml::Fn<void(void*)> renderGameClient{"?Render@GameClient@@QEAAXXZ"};
dk2ml::Fn<void(void*)> renderVisionCone{"?RenderVolumetricHumanFOV@GameRenderer@@AEAAXXZ", dk2ml::Optional};
dk2ml::Fn<void(void*)> renderHoverVision{"?RenderPaths_HoverFOVPreview@GameRenderer@@AEAAXXZ", dk2ml::Optional};
dk2ml::Fn<void(const void*)> renderWaypointVision{"?RenderPaths_ActionWaypointsFOVPreview@GameRenderer@@AEBAXXZ", dk2ml::Optional};
dk2ml::Fn<void(void*, int, int, int, bool)> buildRenderLists{"?BuildRenderLists@GameRenderer@@AEAAXHHH_N@Z"};
dk2ml::Field<std::byte> renderObjects{"Entity_Client", "m_renderObjects"};
dk2ml::Field<int> renderObjectCount{"List<unsigned int>", "m_elements"};
dk2ml::Field<uint32_t*> renderObjectIds{"List<unsigned int>", "m_list"};
dk2ml::Field<std::byte> renderPool{"GameRenderer", "m_renderObjectsPool"};
dk2ml::Field<std::byte*> poolData{"List<sRenderObject>", "m_list"};
dk2ml::Field<int> poolCount{"List<sRenderObject>", "m_elements"};
dk2ml::Field<const void*> objectTemplate{"sRenderObject", "pTemplate"};
dk2ml::Field<char> modelName{"sRenderObject_Template", "fileName"};
dk2ml::Field<char> modelAttachment{"sRenderObject_Template", "attachSlot"};
dk2ml::Field<void*> animationManager{"Entity_Client", "m_pAnimManager"};
dk2ml::Field<std::byte> skeleton{"KHM::CAnimationManager", "m_skeleton"};
dk2ml::Field<std::byte> skeletonNodes{"KHM::sSkeleton", "nodes"}, skeletonAttachments{"KHM::sSkeleton", "lAttachments"};
dk2ml::Field<int> skeletonCount{"KHM::sSkeleton", "numNodes"};
dk2ml::Field<int> attachmentCount{"List<KHM::sSkeletonNode>", "m_elements"};
dk2ml::Field<const std::byte*> attachmentData{"List<KHM::sSkeletonNode>", "m_list"};
dk2ml::Field<int> nodeId{"KHM::sSkeletonNode", "iNodeId"}, parentId{"KHM::sSkeletonNode", "iParentBoneId"};
dk2ml::Field<int> mountId{"sRenderObject", "attachToNode"};
dk2ml::Fn<const void*(const void*, const char*)> findSkeletonNode{
    "?GetNodeByName@sSkeleton@KHM@@QEBAPEBUsSkeletonNode@2@PEBD@Z"};
constexpr size_t skeletonNodeSize = 168;
constexpr size_t renderObjectSize = 176, modelNameSize = 128;
dk2ml::Global<uint32_t> pointerJustDown{"?m_buttonsJustDown@PointerState@@0IA"};
struct PointerCoordinates { float x, y; };
dk2ml::Global<PointerCoordinates> gamePointer{"?m_cursor@PointerState@@0VVector2@@A"};
constexpr int cameraOffsetStep = 6, cameraOffsetMin = 24, cameraOffsetMax = 90;
constexpr float defaultCameraOffset = 0.30f;

struct Settings {
    int toggle = VK_F10;
    float verticalFov = 75;
    float sensitivity = 0.14f;
    float eyeHeight = 1.65f;
    float eyeOffset = 0.05f;
    float forwardOffset = defaultCameraOffset;
    float zoomFov = 45;
    bool diagnostics = true;
    float movementSpeed = 1.10f, sprintMultiplier = 1.35f;
} settings;

struct Session {
    bool active = false;
    bool keyArmed = false;
    uint32_t target = 0;
    void* owner = nullptr;
    float yaw = 0;
    float pitch = 0;
    ULONGLONG lastTrace = 0, lastView = 0;
    ULONGLONG nextRenderTrace = 0;
    float displayedFov = 0;
    float crouchEyeDrop = 0;
    ULONGLONG lastEyeHeightUpdate = 0;
    bool interactArmed = false;
    bool vaultArmed = false;
    bool crouchArmed = false;
    bool detonateArmed = false;
    bool fireModeArmed = false;
    ULONGLONG vaultUntil = 0;
    uint64_t vaultRoute = 0;
    bool grenadeArmed = false, cycleArmed = false, cancelGrenade = false;
    bool grenadeCameraReady = false;
    ULONGLONG grenadeSwitchUntil = 0;
    int grenadeSlot = 0, nextGrenadeSlot = 0;
    CameraState grenadeCamera{};
    ULONGLONG resumeDoorUntil = 0;
    bool doorViewFrozen = false;
    CameraState doorView{};
    std::array<bool, 3> tuneArmed{};
    ULONGLONG feedbackUntil = 0;
    char feedback[96]{};
    char locomotionClip[64]{};
    ULONGLONG nextAnimationTrace = 0;
    unsigned animationClipChanges = 0, animationRestartRequests = 0;
} session;

struct FacingScope {
    void* actor = nullptr;
    Vec3 direction{};
};
thread_local FacingScope facing;

struct Overlay {
    void* owner = nullptr;
    CameraState stock{};
    Vec3 subjectOrigin{};
    bool sampleAtRender = false;
} overlay;

void Restore(void* owner) {
    if (owner && owner == overlay.owner) RestoreCamera(Camera(owner), overlay.stock);
    overlay.owner = nullptr;
    overlay.sampleAtRender = false;
}
bool Focused() { return loader->IsGameFocused() != 0; }
bool NativeInteraction() {
    return fps_ui::InteractionMenuOpen(*loader) || grenade_visuals::NativeTargeting() ||
        (session.grenadeSwitchUntil && GetTickCount64() < session.grenadeSwitchUntil);
}
bool MenuOpen() { return loader->IsGameMenuOpen() || NativeInteraction(); }
bool TacticalMenuOpen() { return !NativeInteraction() && loader->IsGameMenuOpen(); }

void CenterSelectionCursor() {
    POINT center{};
    if (Focused() && MouseLook::Center(static_cast<HWND>(loader->GetGameWindow()), center))
        *gamePointer = {static_cast<float>(center.x), static_cast<float>(center.y)};
}

void SuspendFps(bool restoreUi) {
    fps_weapons::Reset();
    fps_ui::ReleaseWaypointMenu(*loader, restoreUi);
    session.lastView = 0;
    session.tuneArmed.fill(false);
    session.interactArmed = false;
    session.fireModeArmed = false;
    mouse.Release(*loader, Focused());
}

void End(const char* why, bool restore = true) {
    if (restore && *client == session.owner && loader->GetGameState() == running.Get() && TacticalMission(*client))
        movement.Suspend(*client, why);
    else movement.Forget();
    if (restore) Restore(*client);
    else overlay.owner = nullptr;
    const bool live = restore && *client == session.owner && loader->GetGameState() == running.Get();
    SuspendFps(live);
    if (live && session.active) CenterSelectionCursor();
    if (session.active) loader->Log("first person off: %s (operator %u)", why, session.target);
    session = {};
}

bool CanRun(void* owner) {
    return owner && owner == *client && loader->GetGameState() == running.Get() && TacticalMission(owner);
}

bool PlanningPressed() {
    static bool held = false;
    const bool down = (GetAsyncKeyState('N') & 0x8000) != 0;
    const bool wasHeld = std::exchange(held, down);
    return down && !wasHeld;
}

bool TogglePressed() {
    const bool down = (GetAsyncKeyState(settings.toggle) & 0x8000) != 0;
    if (!down) {
        session.keyArmed = true;
        return false;
    }
    return std::exchange(session.keyArmed, false);
}

int BeforeUpdate(DK2ML_Regs* regs, void*) {
    if (!ready) return DK2ML_CALL_ORIGINAL;
    regs->scratch[0] = 0;
    void* owner = dk2ml::Arg<void*>(regs, 0);
    if (!owner || owner != *client) return DK2ML_CALL_ORIGINAL;
    const bool planning = PlanningPressed();
    Restore(owner);
    if (!CanRun(owner)) {
        End("mission unavailable");
        return DK2ML_CALL_ORIGINAL;
    }
    if (!Focused() || TacticalMenuOpen()) {
        movement.Suspend(*client, "menu or focus loss");
        SuspendFps(false);
        session.keyArmed = false;
        return DK2ML_CALL_ORIGINAL;
    }
    const bool toggle = TogglePressed();
    if (!NativeInteraction() && (toggle || planning)) {
        if (session.active) {
            if (planning) pauseMission(owner, false);
            End("toggle");
        } else if (const auto* actor = SelectedOperator(owner)) {
            const Vec3 direction = forward(actor);
            if (Finite(direction) && std::hypot(direction.x, direction.z) > 0.001f) {
                session.active = true;
                session.owner = owner;
                session.target = entityId(actor);
                constexpr float degrees = 57.2957795f;
                session.yaw = -std::atan2(direction.x, -direction.z) * degrees;
                session.pitch = 0;
                if (planning) pauseMission(owner, false);
                loader->Log("first person on: operator %u", session.target);
            }
        } else {
            loader->Log("toggle ignored: select a living locally controlled operator");
        }
    }
    regs->scratch[0] = reinterpret_cast<uintptr_t>(owner);
    return DK2ML_CALL_ORIGINAL;
}

float RequestedCameraOffset(const void* actor) {
    constexpr float stanceOffset = 0.48f;
    return movement_engine::IsCrouched(actor) || movement.SprintAnimation() ? stanceOffset : settings.forwardOffset;
}

void UpdateEyeHeight(const void* actor) {
    constexpr float crouchDrop = 0.42f;
    const float target = movement_engine::IsCrouched(actor) ? crouchDrop : 0.0f;
    const auto now = GetTickCount64();
    const auto previous = std::exchange(session.lastEyeHeightUpdate, now);
    if (!previous) {
        session.crouchEyeDrop = target;
        return;
    }
    const float blend = 1.0f - std::exp(-static_cast<float>(now - previous) / 65.0f);
    session.crouchEyeDrop += (target - session.crouchEyeDrop) * blend;
}

float CameraEyeHeight() {
    return settings.eyeHeight + settings.eyeOffset - session.crouchEyeDrop;
}

void TuneFps() {
    constexpr std::array<int, 3> keys{'Y', VK_OEM_4, VK_OEM_6};
    std::array<bool, 3> pressed{};
    for (size_t i = 0; i < keys.size(); ++i) {
        const bool down = (GetAsyncKeyState(keys[i]) & 0x8000) != 0;
        pressed[i] = down && session.tuneArmed[i];
        session.tuneArmed[i] = !down;
    }
    if (pressed[0]) {
        const int current = static_cast<int>(std::lround(settings.forwardOffset * 100));
        const bool rearward = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
        int next = rearward ? ((current - 1) / cameraOffsetStep) * cameraOffsetStep :
            (current / cameraOffsetStep + 1) * cameraOffsetStep;
        next = std::clamp(next, cameraOffsetMin, cameraOffsetMax);
        settings.forwardOffset = next * 0.01f;
        wchar_t value[16]{};
        std::swprintf(value, std::size(value), L"0.%02d", next);
        const bool saved = WritePrivateProfileStringW(L"Camera", L"ForwardOffset", value, configPath.c_str()) != FALSE;
        std::snprintf(session.feedback, sizeof(session.feedback), "Camera offset %.2f%s",
                      settings.forwardOffset, saved ? "" : " (session only)");
        session.feedbackUntil = GetTickCount64() + 1700;
        loader->Log("FPS camera offset preset: requested=%.2f saved=%d", settings.forwardOffset, saved ? 1 : 0);
    }
    const int step = static_cast<int>(pressed[2]) - static_cast<int>(pressed[1]);
    if (step) {
        settings.sensitivity = std::clamp(std::round((settings.sensitivity + 0.005f * step) * 1000) * 0.001f, 0.01f, 2.0f);
        wchar_t value[16]{};
        // Persist an ASCII decimal even on systems with a different locale.
        const int thousandths = static_cast<int>(std::lround(settings.sensitivity * 1000));
        std::swprintf(value, std::size(value), L"%d.%03d", thousandths / 1000, thousandths % 1000);
        const bool saved = WritePrivateProfileStringW(L"Camera", L"Sensitivity", value, configPath.c_str()) != FALSE;
        std::snprintf(session.feedback, sizeof(session.feedback), "Mouse sensitivity %d.%03d%s",
                      thousandths / 1000, thousandths % 1000, saved ? "" : " (session only)");
        session.feedbackUntil = GetTickCount64() + 1700;
        loader->Log("FPS mouse sensitivity: %d.%03d saved=%d", thousandths / 1000, thousandths % 1000, saved ? 1 : 0);
    }
}

void AfterUpdate(DK2ML_Regs* regs, void*) {
    if (!ready || !session.active || !regs->scratch[0]) return;
    auto* owner = reinterpret_cast<void*>(regs->scratch[0]);
    if (!CanRun(owner) || owner != session.owner) {
        End("camera owner or mission changed");
        return;
    }
    bool nativeTarget = grenade_visuals::NativeTargeting();
    const auto* selected = SelectedOperator(owner);
    if (session.grenadeSwitchUntil) {
        if (nativeTarget && !session.nextGrenadeSlot && grenade_visuals::Slot(session.target) == session.grenadeSlot) {
            session.grenadeSwitchUntil = 0;
        } else if ((!selected || entityId(selected) == session.target) && GetTickCount64() < session.grenadeSwitchUntil) {
            nativeTarget = true;
        } else {
            session.grenadeSwitchUntil = 0;
            session.nextGrenadeSlot = 0;
            if (!selected && !nativeTarget) {
                auto* previous = movement_engine::FindActor(owner, session.target);
                if (first_person_engine::IsAlive(previous)) grenade_visuals::RestoreOwner(previous);
            }
        }
    }
    if (!nativeTarget) {
        session.grenadeCameraReady = false;
        session.cancelGrenade = false;
        session.grenadeSlot = 0;
    }
    const void* actor = nativeTarget ? movement_engine::FindActor(owner, session.target) : SelectedOperator(owner);
    if (!actor || entityId(actor) != session.target || !first_person_engine::IsAlive(actor)) {
        End("operator changed, died, or was deselected");
        return;
    }
    if (!Focused() || TacticalMenuOpen()) {
        movement.Suspend(*client, "menu or focus loss");
        SuspendFps(false);
        return;
    }
    const Vec3 subjectOrigin = origin(actor);
    Vec3 eye = subjectOrigin;
    UpdateEyeHeight(actor);
    eye.y += CameraEyeHeight();
    auto* camera = Camera(owner);
    const float farClip = farPlane(camera);
    float width = 0, height = 0;
    if (!Finite(eye) || !Viewport(owner, width, height) || !std::isfinite(farClip) || farClip <= 0.08f) {
        End("invalid eye or projection");
        return;
    }
    const bool interactionOpen = nativeTarget || NativeInteraction();
    if (fps_ui::InteractionMenuOpen(*loader) && session.doorViewFrozen) {
        overlay.stock = SaveCamera(camera);
        RestoreCamera(camera, session.doorView);
        overlay.owner = owner;
        fps_ui::HideEntityTooltip(*loader);
        if (session.resumeDoorUntil && GetTickCount64() <= session.resumeDoorUntil &&
            movement_engine::Available() && !movement_engine::MayMove()) {
            session.resumeDoorUntil = 0;
            resumeMission(owner, true);
        }
        return;
    }
    session.doorViewFrozen = false;
    float dx = 0, dy = 0;
    if (!interactionOpen && !mouse.Sample(static_cast<HWND>(loader->GetGameWindow()), *loader, dx, dy)) {
        End("cursor sampling failed");
        return;
    }
    if (!interactionOpen) TuneFps();
    session.yaw = std::remainder(session.yaw - dx * settings.sensitivity, 360.0f);
    session.pitch = std::clamp(session.pitch - dy * settings.sensitivity, -85.0f, 85.0f);
    const Vec3 rotation{session.pitch, session.yaw, 0};
    const Vec3 body = first_person_engine::HorizontalHeading(session.yaw);
    const float horizontal = std::hypot(body.x, body.z);
    const float requestedOffset = RequestedCameraOffset(actor);
    first_person_engine::Clearance clearance{0, "invalid body heading"};
    if (Finite(body) && horizontal > 0.001f) {
        const Vec3 direction{body.x / horizontal, 0, body.z / horizontal};
        clearance = first_person_engine::ClearForwardDistance(owner, actor, eye, direction, requestedOffset);
        eye.x += direction.x * clearance.distance;
        eye.z += direction.z * clearance.distance;
    }
    const ULONGLONG now = GetTickCount64();
    if (!session.lastView) session.displayedFov = settings.verticalFov;
    const float elapsed = session.lastView ? static_cast<float>(std::min(now - session.lastView, 100ull)) : 0;
    session.lastView = now;
    const bool zoomHeld = !interactionOpen && (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;
    const float zoomTarget = zoomHeld ? std::min(settings.zoomFov, settings.verticalFov) : settings.verticalFov;
    session.displayedFov += (zoomTarget - session.displayedFov) * (1 - std::exp(-elapsed / 85.0f));

    overlay.stock = SaveCamera(camera);
    position(camera) = actualPosition(camera) = eye;
    angles(camera) = rotation;
    beauty(camera) = false;
    fov(camera) = session.displayedFov;
    view(camera) = FirstPersonView(eye, session.yaw, session.pitch);
    projection(camera, width, height, session.displayedFov, 0.055f, farClip);
    overlay.owner = owner;
    overlay.subjectOrigin = subjectOrigin;
    overlay.sampleAtRender = !interactionOpen;
    if (interactionOpen) {
        fps_ui::HideEntityTooltip(*loader);
        if (nativeTarget) {
            session.grenadeCamera = SaveCamera(camera);
            session.grenadeCameraReady = true;
            movement.Suspend(owner, "stock grenade targeting", true);
            SuspendFps(false);
            const bool g = (GetAsyncKeyState('G') & 0x8000) != 0;
            if (g && session.grenadeArmed) {
                session.cancelGrenade = true;
                session.nextGrenadeSlot = 0;
            }
            session.grenadeArmed = !g;
            const int capturedSlot = grenade_visuals::Slot(session.target);
            if (capturedSlot) session.grenadeSlot = capturedSlot;
            const bool right = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;
            if (right && session.cycleArmed && !session.cancelGrenade) {
                const int current = session.nextGrenadeSlot ? session.nextGrenadeSlot : session.grenadeSlot;
                const int next = fps_weapons::NextGrenade(movement_engine::FindServerActor(session.target), current);
                if (current && next && next != current) {
                    session.nextGrenadeSlot = next;
                    session.grenadeSwitchUntil = now + 1000;
                }
            }
            session.cycleArmed = !right;
            if (session.nextGrenadeSlot && !grenade_visuals::NativeTargeting()) {
                const int slot = session.nextGrenadeSlot;
                const auto grenade = fps_weapons::DescribeGrenade(movement_engine::FindServerActor(session.target), slot);
                const int index = std::max(0, movement_engine::ReadRoute(actor).cursor);
                if (grenade.remaining > 0 && grenade_visuals::Start(actor, slot, origin(actor), index)) {
                    session.grenadeSlot = slot;
                    session.nextGrenadeSlot = 0;
                    loader->Log("FPS grenade: stock targeting restarted (slot=%d)", slot);
                }
            }
        }
        const bool preserveRunning = session.resumeDoorUntil && now <= session.resumeDoorUntil;
        if (preserveRunning && movement_engine::Available() && !movement_engine::MayMove()) {
            session.resumeDoorUntil = 0;
            resumeMission(owner, true);
            loader->Log("FPS interact: resumed running mission after menu opened");
        }
        return;
    }
    session.resumeDoorUntil = 0;
    fps_ui::HideWaypointMenu(*loader);
    const bool fireModeDown = (GetAsyncKeyState('Z') & 0x8000) != 0;
    if (fireModeDown && session.fireModeArmed) {
        const char* mode = fps_weapons::ToggleSingleFire() ? "Single fire" : "Full auto";
        std::snprintf(session.feedback, sizeof(session.feedback), "%s", mode);
        session.feedbackUntil = now + 1700;
        if (settings.diagnostics) loader->Log("FPS fire mode: %s", mode);
    }
    session.fireModeArmed = !fireModeDown;
    const auto& matrix = view(camera);
    const bool crouchDown = (GetAsyncKeyState('C') & 0x8000) != 0;
    if (crouchDown && session.crouchArmed && movement_engine::CanEdit(actor))
        movement_engine::ToggleCrouch(movement_engine::FindServerActor(session.target));
    session.crouchArmed = !crouchDown;
    const bool detonateDown = (GetAsyncKeyState('B') & 0x8000) != 0;
    if (detonateDown && session.detonateArmed && movement_engine::MayMove()) {
        const int count = grenade_visuals::DetonatePlantedCharges();
        if (count > 0)
            std::snprintf(session.feedback, sizeof(session.feedback), "Detonation requested for %d charge(s)", count);
        else
            std::snprintf(session.feedback, sizeof(session.feedback), "%s",
                          count < 0 ? "Charge shortcut unavailable on this build" : "No planted charges ready");
        session.feedbackUntil = now + 1700;
        if (settings.diagnostics) loader->Log("FPS charge shortcut: requests=%d", count);
    }
    session.detonateArmed = !detonateDown;
    const Vec3 sight{-matrix[8], -matrix[9], -matrix[10]};
    const auto target = first_person_engine::CrosshairTarget(owner, actor, eye, sight);
    const bool interact = (GetAsyncKeyState('E') & 0x8000) != 0;
    const bool request = interact && session.interactArmed;
    session.interactArmed = !interact;
    if (request) {
        fps_weapons::Reset();
        const bool wasRunning = movement_engine::MayMove();
        movement.Suspend(owner, "interaction requested");
        const int waypointIndex = std::max(0, movement_engine::ReadRoute(actor).cursor);
        CenterSelectionCursor();
        const bool opened = fps_ui::OpenInteraction(*loader, actor, target, waypointIndex);
        if (settings.diagnostics) loader->Log("FPS interact: actor=%u opened=%d target=(%.3f,%.3f,%.3f)",
            entityId(actor), opened ? 1 : 0, target.x, target.y, target.z);
        if (opened) {
            session.doorView = SaveCamera(camera);
            session.doorViewFrozen = true;
            overlay.sampleAtRender = false;
            if (wasRunning) session.resumeDoorUntil = now + 150;
            SuspendFps(false);
            return;
        }
    }
    fps_weapons::AimAt(target);
    const bool grenadeKey = (GetAsyncKeyState('G') & 0x8000) != 0;
    const bool startGrenade = grenadeKey && session.grenadeArmed;
    session.grenadeArmed = !grenadeKey;
    if (startGrenade) {
        const int slot = fps_weapons::NextGrenade(movement_engine::FindServerActor(session.target), 0);
        const int index = std::max(0, movement_engine::ReadRoute(actor).cursor);
        if (slot) CenterSelectionCursor();
        if (slot && grenade_visuals::Start(actor, slot, origin(actor), index)) {
            session.grenadeCamera = SaveCamera(camera);
            session.grenadeCameraReady = true;
            overlay.sampleAtRender = false;
            session.grenadeSlot = slot;
            session.cycleArmed = false;
            movement.Suspend(owner, "stock grenade requested", true);
            SuspendFps(false);
            loader->Log("FPS grenade: stock action requested (slot=%d)", slot);
            return;
        }
    }
    const bool vaultDown = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool vaultPressed = vaultDown && session.vaultArmed;
    session.vaultArmed = !vaultDown;
    if (session.vaultRoute) {
        const auto route = movement_engine::ReadRoute(actor);
        const auto here = origin(actor);
        if (now < session.vaultUntil && route.signature == session.vaultRoute &&
            std::hypot(route.end.x - here.x, route.end.z - here.z) > 0.15f) return;
        session.vaultRoute = 0;
    }
    if (vaultPressed && movement_engine::MayMove()) {
        movement.Suspend(owner, "vault requested", true);
        auto* controlled = movement_engine::FindActor(owner, session.target);
        if (controlled == actor && movement_engine::TryVault(controlled, first_person_engine::HorizontalHeading(session.yaw))) {
            session.vaultRoute = movement_engine::ReadRoute(actor).signature;
            session.vaultUntil = now + 5000;
            if (settings.diagnostics) loader->Log("FPS vault: native traversal queued");
            return;
        }
    }
    movement.Tick(owner, actor, matrix);

    if (settings.diagnostics && (session.lastTrace == 0 || now - session.lastTrace >= 1000)) {
        session.lastTrace = now;
        loader->Log("hook pre > stock UpdateCamera > post > view > projection; operator=%u eye=(%.3f,%.3f,%.3f) "
                 "yaw=%.2f pitch=%.2f fov=%.1f look=(%.3f,%.3f,%.3f) mouse=(%.0f,%.0f) body=(%.3f,%.3f) forward=%.3f/%.3f (%s) eyeHeight=%.3f zoom=%d",
                 session.target, eye.x, eye.y, eye.z, session.yaw, session.pitch, session.displayedFov,
                 sight.x, sight.y, sight.z, dx, dy, body.x, body.z, clearance.distance, requestedOffset,
                 clearance.reason, CameraEyeHeight(), zoomHeld ? 1 : 0);
    }
}

thread_local std::array<uint32_t, 128> visibleModels{};

bool IsOnSkeletonBranch(const void* pose, int ancestor, int mount) {
    if (!pose || ancestor < 0 || mount < 0) return false;
    const int bones = skeletonCount(pose);
    const auto* attachments = &skeletonAttachments(pose);
    const int count = attachmentCount(attachments);
    const auto* extra = attachmentData(attachments);
    if (bones < 1 || bones > 64 || count < 0 || count > 256 || (count && !extra)) return false;
    const auto* base = &skeletonNodes(pose);
    for (int depth = 0; mount >= 0 && depth < bones + count; ++depth) {
        if (mount == ancestor) return true;
        const std::byte* node = nullptr;
        for (int i = 0; i < bones + count; ++i) {
            const auto* candidate = i < bones ? base + i * skeletonNodeSize :
                extra + (i - bones) * skeletonNodeSize;
            if (nodeId(candidate) == mount) { node = candidate; break; }
        }
        if (!node) break;
        mount = parentId(node);
    }
    return false;
}

bool IsHeadModel(const void* object, const void* pose, int head) {
    if (IsOnSkeletonBranch(pose, head, mountId(object))) return true;
    const auto* model = objectTemplate(object);
    if (!model) return false;
    const char* slot = &modelAttachment(model);
    // Match the mount used by both raised and deployed NVGs. Weapon optics use other mounts.
    if (std::strncmp(slot, "nvg", sizeof("nvg")) == 0 ||
        std::strncmp(slot, "Bip001 Head", sizeof("Bip001 Head")) == 0) return true;
    const char* name = &modelName(model);
    const auto* end = static_cast<const char*>(std::memchr(name, '\0', modelNameSize));
    if (!end) return false;
    auto path = std::string_view(name, static_cast<size_t>(end - name));
    if (path.rfind("data/models/humans/attachments/", 0) != 0) return false;
    path.remove_prefix(path.find_last_of('/') + 1);
    return path.find("head") != path.npos || path.find("helmet") != path.npos || path.rfind("nvg_", 0) == 0;
}

int HideFpsVision(DK2ML_Regs*, void*) {
    return ready && session.active && GetCurrentThreadId() == gameThread && overlay.owner &&
        overlay.owner == session.owner && CanRun(session.owner) && Focused() && !TacticalMenuOpen()
        ? DK2ML_SKIP_ORIGINAL : DK2ML_CALL_ORIGINAL;
}

int HideLocalOperator(DK2ML_Regs* regs, void*) {
    regs->scratch[0] = 0;
    if (!ready || !session.active || GetCurrentThreadId() != gameThread ||
        !overlay.owner || overlay.owner != session.owner || !CanRun(session.owner) || !Focused() ||
        TacticalMenuOpen()) return DK2ML_CALL_ORIGINAL;
    auto* actor = movement_engine::FindActor(session.owner, session.target);
    if (!first_person_engine::IsAlive(actor)) return DK2ML_CALL_ORIGINAL;
    auto* list = &renderObjects(actor);
    auto& count = renderObjectCount(list);
    auto*& ids = renderObjectIds(list);
    if (!ids || ids == visibleModels.data() || count <= 0 ||
        static_cast<size_t>(count) > visibleModels.size()) return DK2ML_CALL_ORIGINAL;
    const auto* pool = &renderPool(dk2ml::Arg<void*>(regs, 0));
    const auto* data = poolData(pool);
    const int objects = poolCount(pool);
    if (!data || objects <= 0) return DK2ML_CALL_ORIGINAL;
    const auto* manager = animationManager(actor);
    const auto* pose = manager ? &skeleton(manager) : nullptr;
    const auto* headNode = pose ? findSkeletonNode(pose, "Bip001 Head") : nullptr;
    const int head = headNode ? nodeId(headNode) : -1;
    int visible = 0;
    for (int i = 0; i < count; ++i) {
        const uint32_t id = ids[i];
        if (id >= static_cast<uint32_t>(objects)) {
            visibleModels[visible++] = id;
            continue;
        }
        const auto* object = data + id * renderObjectSize;
        if (!IsHeadModel(object, pose, head))
            visibleModels[visible++] = id;
    }
    if (visible == count) return DK2ML_CALL_ORIGINAL;
    regs->scratch[0] = reinterpret_cast<uintptr_t>(list);
    regs->scratch[1] = reinterpret_cast<uintptr_t>(ids);
    regs->scratch[2] = static_cast<uint64_t>(count);
    ids = visibleModels.data();
    count = visible;
    return DK2ML_CALL_ORIGINAL;
}

void RestoreLocalOperator(DK2ML_Regs* regs, void*) {
    if (auto* list = reinterpret_cast<void*>(regs->scratch[0])) {
        renderObjectIds(list) = reinterpret_cast<uint32_t*>(regs->scratch[1]);
        renderObjectCount(list) = static_cast<int>(regs->scratch[2]);
    }
}

int RefreshRenderCamera(DK2ML_Regs* regs, void*) {
    if (!ready || !session.active || !overlay.sampleAtRender || GetCurrentThreadId() != gameThread)
        return DK2ML_CALL_ORIGINAL;
    auto* owner = dk2ml::Arg<void*>(regs, 0);
    if (owner != overlay.owner || owner != session.owner || !CanRun(owner) || !Focused() || MenuOpen())
        return DK2ML_CALL_ORIGINAL;
    const auto* actor = SelectedOperator(owner);
    if (!actor || entityId(actor) != session.target || !first_person_engine::IsAlive(actor))
        return DK2ML_CALL_ORIGINAL;
    const auto latest = origin(actor);
    const auto prior = overlay.subjectOrigin;
    if (!Finite(latest) || (latest.x == prior.x && latest.y == prior.y && latest.z == prior.z))
        return DK2ML_CALL_ORIGINAL;
    Vec3 eye{latest.x, latest.y + CameraEyeHeight(), latest.z};
    const auto heading = first_person_engine::HorizontalHeading(session.yaw);
    const auto offset = first_person_engine::ClearForwardDistance(owner, actor, eye, heading, RequestedCameraOffset(actor));
    eye.x += offset.distance * heading.x;
    eye.z += offset.distance * heading.z;
    auto* camera = Camera(owner);
    position(camera) = actualPosition(camera) = eye;
    view(camera) = FirstPersonView(eye, session.yaw, session.pitch);
    overlay.subjectOrigin = latest;
    const auto now = GetTickCount64();
    if (settings.diagnostics && now >= session.nextRenderTrace) {
        loader->Log("FPS render anchor: operator=%u post-update delta=(%.4f,%.4f,%.4f)",
                    session.target, latest.x - prior.x, latest.y - prior.y, latest.z - prior.z);
        session.nextRenderTrace = now + 1000;
    }
    return DK2ML_CALL_ORIGINAL;
}

void MapLoaded(const DK2ML_Event*, void*) {
    if (ready) End("map loaded", false);
}

void Frame(const DK2ML_Event*, void*) {
    if (!ready || !session.active) return;
    void* owner = *client;
    if (owner != session.owner || loader->GetGameState() != running.Get()) {
        End("mission ended", owner && owner == session.owner);
    } else if (!Focused() || TacticalMenuOpen()) {
        Restore(owner);
        movement.Suspend(*client, "menu or focus loss");
        SuspendFps(false);
        session.keyArmed = false;
    } else if (overlay.owner == owner) {
        if (NativeInteraction()) {
            fps_ui::HideEntityTooltip(*loader);
            if (grenade_visuals::NativeTargeting() || session.grenadeSwitchUntil) {
                const auto grenade = fps_weapons::DescribeGrenade(movement_engine::FindServerActor(session.target),
                    session.nextGrenadeSlot ? session.nextGrenadeSlot : session.grenadeSlot);
                if (grenade.name) {
                    char status[160]{};
                    std::snprintf(status, sizeof(status), "%s  %d/%u", grenade.name, grenade.remaining, grenade.capacity);
                    fps_ui::GrenadeStatus(owner, status, grenade.image);
                }
            }
            return;
        }
        fps_ui::HideWaypointMenu(*loader);
        const char* feedback = GetTickCount64() < session.feedbackUntil ? session.feedback : nullptr;
        fps_ui::Crosshair(owner, feedback);
    }
}

bool OwnsFpsInput() {
    if (!ready || !session.active || !CanRun(session.owner) || !Focused() || MenuOpen())
        return false;
    const auto* actor = SelectedOperator(session.owner);
    return actor && entityId(actor) == session.target;
}

thread_local CameraState savedDragCamera{};

int BeforeGrenadeDrag(DK2ML_Regs* regs, void*) {
    regs->scratch[0] = 0;
    if (GetCurrentThreadId() != gameThread || !ready || !session.active || !session.grenadeCameraReady ||
        !CanRun(session.owner) || !Focused() || !grenade_visuals::NativeTargeting()) return DK2ML_CALL_ORIGINAL;
    auto* camera = Camera(session.owner);
    savedDragCamera = SaveCamera(camera);
    RestoreCamera(camera, session.grenadeCamera);
    regs->scratch[0] = reinterpret_cast<uintptr_t>(camera);
    // The stock captured handler treats the right-button edge as cancel.
    constexpr uint32_t rightButton = 1u << 2;
    regs->scratch[1] = *pointerJustDown & rightButton;
    const bool cancel = (session.cancelGrenade || session.nextGrenadeSlot) && grenade_visuals::Slot(session.target);
    *pointerJustDown = (*pointerJustDown & ~rightButton) | (cancel ? rightButton : 0u);
    if (cancel && session.cancelGrenade) {
        session.cancelGrenade = false;
        loader->Log("FPS grenade: stock cancel requested");
    }
    return DK2ML_CALL_ORIGINAL;
}

void AfterGrenadeDrag(DK2ML_Regs* regs, void*) {
    if (auto* camera = reinterpret_cast<void*>(regs->scratch[0])) {
        *pointerJustDown = (*pointerJustDown & ~(1u << 2)) | static_cast<uint32_t>(regs->scratch[1]);
        RestoreCamera(camera, savedDragCamera);
    }
}

int KeepWeaponRaised(DK2ML_Regs* regs, void*) {
    if (GetCurrentThreadId() != gameThread || !OwnsFpsInput()) return DK2ML_CALL_ORIGINAL;
    auto* actor = movement_engine::FindServerActor(session.target);
    return fps_weapons::IsEquippedFirearm(actor, dk2ml::Arg<void*>(regs, 0)) ?
        DK2ML_SKIP_ORIGINAL : DK2ML_CALL_ORIGINAL;
}

int BlockTacticalPointer(DK2ML_Regs*, void*) {
    return !fps_ui::OpeningInteraction() && OwnsFpsInput() ? DK2ML_SKIP_ORIGINAL : DK2ML_CALL_ORIGINAL;
}

int BlockRightPointer(DK2ML_Regs* regs, void* user) {
    if (ready && session.active && CanRun(session.owner) && Focused() && grenade_visuals::NativeTargeting())
        return DK2ML_SKIP_ORIGINAL;
    return BlockTacticalPointer(regs, user);
}

int SuppressHoverCard(DK2ML_Regs* regs, void*) {
    if (!ready || !session.active || !CanRun(session.owner)) return DK2ML_CALL_ORIGINAL;
    if (!fps_ui::updateEntityTooltip && !fps_ui::IsFloatingHumanTooltip(dk2ml::Arg<void*>(regs, 0)))
        return DK2ML_CALL_ORIGINAL;
    fps_ui::HideEntityTooltip(*loader);
    return DK2ML_SKIP_ORIGINAL;
}

int SuppressAutoFire(DK2ML_Regs* regs, void*) {
    auto* actor = dk2ml::Arg<void*>(regs, 0);
    if (GetCurrentThreadId() != gameThread || !actor || !session.active || entityId(actor) != session.target ||
        actor != movement_engine::FindServerActor(session.target) || !OwnsFpsInput()) return DK2ML_CALL_ORIGINAL;
    dk2ml::SetResult(regs, static_cast<int>(fps_weapons::aiWaiting.Get()));
    return DK2ML_SKIP_ORIGINAL;
}

int DirectNativeFire(DK2ML_Regs* regs, void*) {
    if (GetCurrentThreadId() == gameThread) fps_weapons::AlignNativeShot(regs);
    return DK2ML_CALL_ORIGINAL;
}

int MaskKeys(DK2ML_Regs* regs, void*) {
    regs->scratch[0] = 0;
    if (ready && session.active && CanRun(session.owner) && Focused() && !MenuOpen() &&
        movement_engine::Available()) {
        const auto* actor = SelectedOperator(session.owner);
        if (actor && entityId(actor) == session.target && movement_engine::CanEdit(actor)) {
            regs->scratch[0] = 1;
            movement_engine::MaskMovementKeys(&regs->scratch[1]);
        }
    }
    return DK2ML_CALL_ORIGINAL;
}

void RestoreKeys(DK2ML_Regs* regs, void*) {
    if (regs->scratch[0]) movement_engine::RestoreMovementKeys(&regs->scratch[1]);
}

int ScaleAdvance(DK2ML_Regs* regs, void*) {
    if (ready) movement.ScaleAdvance(regs);
    return DK2ML_CALL_ORIGINAL;
}

void SteerAdvance(DK2ML_Regs* regs, void*) {
    if (ready) movement.SteerAdvance(regs);
}

int BeginNativeMovement(DK2ML_Regs* regs, void*) {
    regs->scratch[0] = ready && GetCurrentThreadId() == gameThread && OwnsFpsInput() &&
        movement.BeginNativeTick(dk2ml::Arg<void*>(regs, 0), dk2ml::Arg<int>(regs, 1));
    return DK2ML_CALL_ORIGINAL;
}

void EndNativeMovement(DK2ML_Regs* regs, void*) {
    if (regs->scratch[0]) movement.EndNativeTick();
}

int BeforeHumanState(DK2ML_Regs* regs, void*) {
    regs->scratch[0] = 0;
    if (GetCurrentThreadId() != gameThread || !OwnsFpsInput()) return DK2ML_CALL_ORIGINAL;
    const auto* actor = dk2ml::Arg<const void*>(regs, 0);
    Vec3 direction{};
    float speed = 0;
    if (!actor || actor != SelectedOperator(session.owner) ||
        !movement.LocalLocomotion(forward(actor), direction, speed)) return DK2ML_CALL_ORIGINAL;
    if (const auto* state = first_person_engine::BeginLocomotionState(
            dk2ml::Arg<const void*>(regs, 1), direction, speed, movement.SprintAnimation())) {
        dk2ml::SetArg(regs, 1, state);
        regs->scratch[0] = 1;
    }
    return DK2ML_CALL_ORIGINAL;
}

void AfterHumanState(DK2ML_Regs* regs, void*) {
    if (regs->scratch[0]) first_person_engine::EndLocomotionState();
}

int PreserveLocomotionPhase(DK2ML_Regs* regs, void*) {
    if (GetCurrentThreadId() != gameThread || !OwnsFpsInput()) return DK2ML_CALL_ORIGINAL;
    const auto* actor = dk2ml::Arg<const void*>(regs, 0);
    const char* clip = dk2ml::Arg<const char*>(regs, 1);
    if (!actor || actor != SelectedOperator(session.owner) || !clip) return DK2ML_CALL_ORIGINAL;
    const bool locomotion = std::strncmp(clip, "walk", 4) == 0 ||
        std::strncmp(clip, "strafe", 6) == 0 || std::strncmp(clip, "run", 3) == 0 ||
        std::strcmp(clip, "sprint") == 0;
    if (locomotion && dk2ml::Arg<bool>(regs, 4)) {
        dk2ml::SetArg(regs, 4, false);
        ++session.animationRestartRequests;
    }
    if (std::strcmp(session.locomotionClip, clip) != 0) {
        std::snprintf(session.locomotionClip, sizeof(session.locomotionClip), "%s", clip);
        ++session.animationClipChanges;
    }
    const auto now = GetTickCount64();
    if (settings.diagnostics && now >= session.nextAnimationTrace) {
        loader->Log("FPS animation: clip=%s changes=%u locomotion restart requests=%u",
                    session.locomotionClip, session.animationClipChanges, session.animationRestartRequests);
        session.nextAnimationTrace = now + 500;
        session.animationClipChanges = session.animationRestartRequests = 0;
    }
    return DK2ML_CALL_ORIGINAL;
}

int BeforeClientHumanUpdate(DK2ML_Regs* regs, void*) {
    regs->scratch[0] = 0;
    if (GetCurrentThreadId() != gameThread || !ready || !session.active) return DK2ML_CALL_ORIGINAL;
    auto* actor = dk2ml::Arg<void*>(regs, 0);
    if (!actor || entityId(actor) != session.target || !OwnsFpsInput() ||
        actor != SelectedOperator(session.owner)) return DK2ML_CALL_ORIGINAL;
    regs->scratch[0] = first_person_engine::BeginClientPose(actor, session.yaw, session.pitch);
    return DK2ML_CALL_ORIGINAL;
}

void AfterClientHumanUpdate(DK2ML_Regs* regs, void*) {
    if (regs->scratch[0]) first_person_engine::EndClientPose();
}

int BeforeHumanUpdate(DK2ML_Regs* regs, void*) {
    regs->scratch[0] = 0;
    if (GetCurrentThreadId() != gameThread || !ready || !session.active || facing.actor)
        return DK2ML_CALL_ORIGINAL;

    auto* actor = dk2ml::Arg<void*>(regs, 0);
    if (!actor || entityId(actor) != session.target ||
        actor != movement_engine::FindServerActor(session.target) || !first_person_engine::IsAlive(actor) ||
        !CanRun(session.owner) || !Focused() || MenuOpen()) return DK2ML_CALL_ORIGINAL;
    const auto* selected = SelectedOperator(session.owner);
    if (!selected || entityId(selected) != session.target || !movement_engine::CanEdit(selected))
        return DK2ML_CALL_ORIGINAL;

    facing = {actor, first_person_engine::HorizontalHeading(session.yaw)};
    regs->scratch[0] = 1;
    first_person_engine::ApplyFacing(actor, facing.direction);
    static std::array<bool, 2> held{};
    constexpr std::array<int, 2> keys{'1', '2'};
    std::array<bool, 2> pressed{};
    for (size_t i = 0; i < keys.size(); ++i) {
        const bool down = (GetAsyncKeyState(keys[i]) & 0x8000) != 0;
        pressed[i] = down && !held[i];
        held[i] = down;
    }
    if (movement_engine::MayMove()) {
        if ((pressed[0] || pressed[1]) && fps_weapons::EquipSlot(actor, pressed[1]))
            return DK2ML_CALL_ORIGINAL;
    }
    fps_weapons::Update(actor, *loader, settings.diagnostics);
    return DK2ML_CALL_ORIGINAL;
}

void AfterHumanUpdate(DK2ML_Regs* regs, void*) {
    if (!regs->scratch[0]) return;
    const auto scope = std::exchange(facing, {});
    if (scope.actor == movement_engine::FindServerActor(session.target) && first_person_engine::IsAlive(scope.actor))
        first_person_engine::ApplyFacing(scope.actor, scope.direction);
}

int KeepPlayerFacing(DK2ML_Regs* regs, void*) {
    if (facing.actor && dk2ml::Arg<void*>(regs, 0) == facing.actor)
        dk2ml::SetArg(regs, 1, static_cast<const Vec3*>(&facing.direction));
    return DK2ML_CALL_ORIGINAL;
}

int BeforeWriteHumanState(DK2ML_Regs* regs, void*) {
    regs->scratch[0] = 0;
    if (GetCurrentThreadId() != gameThread || !OwnsFpsInput()) return DK2ML_CALL_ORIGINAL;
    auto* actor = dk2ml::Arg<void*>(regs, 0);
    if (actor && actor == movement_engine::FindServerActor(session.target) && first_person_engine::IsAlive(actor)) {
        first_person_engine::BeginSharedAim(actor, session.yaw, *regs);
        const float speed = movement.SnapshotSpeed();
        if (speed > 0) movement_engine::BeginSnapshotMovement(actor, speed, movement.SprintAnimation());
    }
    return DK2ML_CALL_ORIGINAL;
}

void AfterWriteHumanState(DK2ML_Regs* regs, void*) {
    if (regs->scratch[0]) movement_engine::EndSnapshotMovement();
    first_person_engine::EndSharedAim(*regs);
}

void LoadSettings(const DK2ML_PluginInfo& info) {
    configPath = info.pluginDir;
    configPath += L"OperatorCamera.ini";
    auto number = [&](const wchar_t* key, float fallback, float minimum, float maximum, const wchar_t* section = L"Camera") {
        wchar_t buffer[64]{};
        GetPrivateProfileStringW(section, key, L"", buffer, 64, configPath.c_str());
        wchar_t* end = nullptr;
        const float value = std::wcstof(buffer, &end);
        return end != buffer && *end == L'\0' && std::isfinite(value) &&
               value >= minimum && value <= maximum ? value : fallback;
    };
    const auto key = GetPrivateProfileIntW(L"Camera", L"ToggleKey", VK_F10, configPath.c_str());
    if (key >= 8 && key <= 254) settings.toggle = static_cast<int>(key);
    settings.verticalFov = number(L"Fov", 75, 35, 110);
    settings.sensitivity = number(L"Sensitivity", 0.14f, 0.01f, 2);
    settings.eyeHeight = number(L"EyeHeight", 1.65f, 0.5f, 2.5f);
    settings.eyeOffset = number(L"EyeOffset", 0.05f, -0.4f, 0.6f);
    settings.forwardOffset = std::max(cameraOffsetMin * 0.01f,
        number(L"ForwardOffset", defaultCameraOffset, 0, cameraOffsetMax * 0.01f));
    settings.zoomFov = number(L"ZoomFov", 45, 20, 110);
    settings.movementSpeed = number(L"Speed", 1.10f, 0.5f, 1.5f, L"Movement");
    settings.sprintMultiplier = number(L"SprintMultiplier", 1.35f, 1.0f, 1.6f, L"Movement");
    settings.diagnostics = GetPrivateProfileIntW(L"Camera", L"Diagnostics", 1, configPath.c_str()) != 0;
}
}

DK2ML_EXPORT int DK2ML_PluginInit(const DK2ML_API* table, const DK2ML_PluginInfo* info) {
    if (!table || !info || table->apiVersion < 3 || table->structSize < sizeof(DK2ML_API)) return 1;
    if (!engine::Validate(*table) || !movement_engine::Validate(*table) || !first_person_engine::Validate(*table) ||
        !fps_ui::Validate(*table) || !fps_weapons::Validate(*table) || !grenade_visuals::Validate(*table) ||
        !ExecutableSymbol(resumeMission.Address()) || !ExecutableSymbol(pauseMission.Address()) ||
        !ExecutableSymbol(renderGameClient.Address())) return 2;
    loader = table;
    gameThread = GetCurrentThreadId();
    LoadSettings(*info);
    movement.Configure(*loader, settings.movementSpeed, settings.sprintMultiplier, settings.diagnostics);
    const auto entitySize = table->GetTypeSize("Entity_Client");
    const auto listSize = table->GetTypeSize("List<unsigned int>");
    if (!ExecutableSymbol(findSkeletonNode.Address()) ||
        animationManager.Offset() != 376 || skeleton.Offset() != 0 ||
        table->GetTypeSize("KHM::sSkeleton") != 16936 ||
        table->GetTypeSize("KHM::CAnimationManager") < 16936 ||
        table->GetTypeSize("KHM::sSkeletonNode") != skeletonNodeSize ||
        table->GetTypeSize("List<KHM::sSkeletonNode>") != 24 ||
        skeletonCount.Offset() != 0 || skeletonNodes.Offset() != 8 || skeletonAttachments.Offset() != 10760 ||
        attachmentCount.Offset() != 16 || attachmentData.Offset() != 8 ||
        nodeId.Offset() != 148 || parentId.Offset() != 152 || mountId.Offset() != 168) return 2;
    if (!ExecutableSymbol(buildRenderLists.Address()) || listSize != 24 ||
        renderObjectIds.Offset() != 8 || poolData.Offset() != 8 || poolCount.Offset() != 16 ||
        table->GetTypeSize("List<sRenderObject>") != 24 || renderPool.Offset() < 0 ||
        static_cast<size_t>(renderPool.Offset()) + listSize > table->GetTypeSize("GameRenderer") ||
        table->GetTypeSize("sRenderObject") != renderObjectSize || objectTemplate.Offset() != 160 ||
        modelName.Offset() != 0 || modelAttachment.Offset() != 128 ||
        table->GetTypeSize("sRenderObject_Template") < 176 ||
        renderObjectCount.Offset() != 16 || renderObjects.Offset() < 0 ||
        static_cast<size_t>(renderObjects.Offset()) + listSize > entitySize) return 2;
    struct Hook {
        void* target;
        DK2ML_PreFn before;
        DK2ML_PostFn after;
    };
    for (auto* pass : {renderVisionCone.Address(), renderHoverVision.Address(), renderWaypointVision.Address()})
        if (pass && !ExecutableSymbol(pass)) return 2;
    const Hook hooks[]{
        {update.Address(), BeforeUpdate, AfterUpdate},
        {renderGameClient.Address(), RefreshRenderCamera, nullptr},
        {renderVisionCone.Address(), HideFpsVision, nullptr},
        {renderHoverVision.Address(), HideFpsVision, nullptr},
        {renderWaypointVision.Address(), HideFpsVision, nullptr},
        {buildRenderLists.Address(), HideLocalOperator, RestoreLocalOperator},
        {fps_ui::InteractionLayoutAddress(), fps_ui::BeforeInteractionLayout, fps_ui::AfterInteractionLayout},
        {movement_engine::keyboardEvents.Address(), MaskKeys, RestoreKeys},
        {movement_engine::cameraControls.Address(), MaskKeys, RestoreKeys},
        {grenade_visuals::capturedDrag.Address(), BeforeGrenadeDrag, AfterGrenadeDrag},
        {movement_engine::DirectSupported() ? movement_engine::directTick.Address() : nullptr,
         BeginNativeMovement, EndNativeMovement},
        {movement_engine::advance.Address(), ScaleAdvance, SteerAdvance},
        {first_person_engine::humanUpdate.Address(), BeforeHumanUpdate, AfterHumanUpdate},
        {first_person_engine::writeHumanState.Address(), BeforeWriteHumanState, AfterWriteHumanState},
        {first_person_engine::clientHumanUpdate.Address(), BeforeClientHumanUpdate, AfterClientHumanUpdate},
        {first_person_engine::setPrimaryAnimation.Address(), PreserveLocomotionPhase, nullptr},
        {movement_engine::DirectSupported() ? first_person_engine::receiveHumanState.Address() : nullptr,
         BeforeHumanState, AfterHumanState},
        {first_person_engine::setForward.Address(), KeepPlayerFacing, nullptr},
        {fps_ui::leftDown.Address(), BlockTacticalPointer, nullptr},
        {fps_ui::leftClick.Address(), BlockTacticalPointer, nullptr},
        {fps_ui::leftDrag.Address(), BlockTacticalPointer, nullptr},
        {fps_ui::rightDown.Address(), BlockRightPointer, nullptr},
        {fps_ui::rightClick.Address(), BlockRightPointer, nullptr},
        {fps_ui::rightDrag.Address(), BlockRightPointer, nullptr},
        {fps_ui::openWaypointMenu.Address(), BlockTacticalPointer, nullptr},
        {fps_ui::mapToGui.Address(), fps_ui::BeginInteractionAnchor, fps_ui::PlaceInteractionAnchor},
        {fps_ui::updateEntityTooltip ? fps_ui::updateEntityTooltip.Address() : fps_ui::updateHumanTooltip.Address(),
         SuppressHoverCard, nullptr},
        {fps_weapons::aiShoot.Address(), SuppressAutoFire, nullptr},
        {fps_weapons::firearmFire.Address(), DirectNativeFire, nullptr},
        {fps_weapons::firearmGuard.Address(), KeepWeaponRaised, nullptr},
    };
    if (loader->Subscribe(DK2ML_EVENT_MAP_LOADED, MapLoaded, nullptr) != DK2ML_OK ||
        loader->Subscribe(DK2ML_EVENT_FRAME, Frame, nullptr) != DK2ML_OK) return 3;
    for (const auto& hook : hooks) {
        if (!hook.target) continue;
        if (loader->CreateSafeHook(hook.target, hook.before, hook.after, nullptr) != DK2ML_OK) {
            loader->Log("startup refused: required hook registration failed");
            return 3;
        }
    }
    for (const auto& hook : hooks) {
        if (!hook.target) continue;
        if (loader->EnableHook(hook.target) != DK2ML_OK) {
            for (const auto& rollback : hooks) if (rollback.target) loader->DisableHook(rollback.target);
            loader->Log("startup refused: required hook could not be enabled");
            return 4;
        }
    }
    ready = true;
    loader->Log("first-person facing ready: client forward offset=%.2f with collision ray", settings.forwardOffset);
    loader->Log("FPS pose ready: local upper-body yaw and pitch with native lower-body interpolation");
    loader->Log("FPS controls ready: LMB fire, Z fire mode, R reload, E interact, RMB zoom %.1f; tactical pointer masked", settings.zoomFov);
    loader->Log("movement ready: WASD, speed=%.2fx, Shift=%.2fx, local authority required", settings.movementSpeed, settings.sprintMultiplier);
    loader->Log("ready: supported Steam 1.14; toggle=%d fov=%.1f sensitivity=%.3f eye=%.2f offset=%.2f diagnostics=%d",
             settings.toggle, settings.verticalFov, settings.sensitivity, settings.eyeHeight, settings.eyeOffset,
             settings.diagnostics ? 1 : 0);
    return 0;
}
