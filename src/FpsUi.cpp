#include "FpsUi.h"
#include <cmath>
#include <cstring>
#include <initializer_list>

namespace fps_ui {
using engine::Vec3;
using namespace dk2ml;
Fn<void(void*, const void*)>
    leftDown{"?Button1_Down@GameInput@@QEAAXAEBUsButtonDownState@1@@Z"},
    rightDown{"?Button2_Down@GameInput@@QEAAXAEBUsButtonDownState@1@@Z"};
Fn<void(void*, const void*, const Vec3*)>
    leftClick{"?Button1_Click@GameInput@@QEAAXAEBUsButtonDownState@1@VVector3@@@Z"},
    rightClick{"?Button2_Click@GameInput@@QEAAXAEBUsButtonDownState@1@VVector3@@@Z"},
    leftDrag{"?Button1_Drag@GameInput@@QEAAXAEBUsButtonDownState@1@VVector3@@@Z"},
    rightDrag{"?Button2_Drag@GameInput@@QEAAXAEBUsButtonDownState@1@VVector3@@@Z"};
Fn<void(void*, const void*, int)> openWaypointMenu{"?OpenWaypointMenu@GameGUI@@QEAAXPEBVActionWP_Client@@W4eOpenWaypointsType@1@@Z"};
Fn<void*(const void*, void*, const Vec3*)> mapToGui{
    "?ConvertMapToGUICoords@GameGUI@@QEBA?AVVector2@@AEBVVector3@@@Z"};
Fn<void(void*)> updateEntityTooltip{"?UpdateEntityTooltip@GameGUI@@AEAAXXZ", Optional},
               updateHumanTooltip{"UpdateHumanTooltip", Optional};

namespace {
struct Vec2 { float x, y; };
Global<void*> gui{"g_pGameGUI"}, imgui{"GImGui"};
Global<void*> gameInput{"g_pGameInput"}, potential{"?s_potential@ActionWP_Client@@2PEAV1@EA"};
Global<void*> guiManager{"?g_pGUIManager@@3PEAVGUIManager@@EA"};
Field<int> guiWidth{"GUIManager", "m_width"};
Fn<void(void*, int)> updateMenuItem{"?Update@Item@GUI@@UEAAXH@Z"};
Field<void*> itemParent{"GUI::Item", "m_parent"};
Field<Vec2> localOrigin{"GUI::Item", "m_localOrigin"}, globalOrigin{"GUI::Item", "m_globalOrigin"};
Field<uint32_t> alignFlags{"GUI::Item", "m_alignFlags"};
Fn<bool(void*, const void*, engine::Vec3*, int)> prepareAction{
    "?UpdatePotentialActionWaypoint@GameInput@@QEAA_NPEBVEntity_Client@@VVector3@@H@Z"};
Field<std::byte> action{"ActionWP_Client", "m_action"};
Field<uint32_t> actionOwner{"sActionWP", "ownerId"}, actionTarget{"sActionWP", "targetId"};
Enum defaultMenu{"GameGUI::eOpenWaypointsType", "OPEN_WAYPOINTS_DEFAULT"};
bool openingInteraction = false, interactionOpen = false;
bool interactionAnchorApplied = false;
void* positionedMenu = nullptr;
Vec2 stockMenuOrigin{};
Field<void*> waypointMenu{"GameGUI", "m_pWaypointMenu"}, humanTooltip{"GameGUI", "m_pHumanTooltip"};
Field<std::byte> io{"ImGuiContext", "IO"};
Field<Vec2> display{"ImGuiIO", "DisplaySize"};
Field<bool> inFrame{"ImGuiContext", "WithinFrameScope"};
Fn<void*()> drawList{"?GetForegroundDrawList@ImGui@@YAPEAUImDrawList@@XZ", Optional};
Fn<void*(void*, size_t, const char*)> viewportDrawList{"GetViewportDrawList", Optional};
Field<std::byte> imguiViewports{"ImGuiContext", "Viewports", Optional};
Field<int> viewportCount{"ImVector<ImGuiViewportP *>", "Size", Optional};
Field<void**> viewportData{"ImVector<ImGuiViewportP *>", "Data", Optional};
bool viewportOverlay = false;
Fn<bool(const char*, bool*, int)> begin{"?Begin@ImGui@@YA_NPEBDPEA_NH@Z"};
Fn<void()> end{"?End@ImGui@@YAXXZ"};
Field<void*> currentWindow{"ImGuiContext", "CurrentWindow"}, windowDraw{"ImGuiWindow", "DrawList"};
Field<std::byte> nextWindow{"ImGuiContext", "NextWindowData"};
Field<int> nextFlags{"ImGuiNextWindowData", "Flags"}, posCondition{"ImGuiNextWindowData", "PosCond"},
           sizeCondition{"ImGuiNextWindowData", "SizeCond"};
Field<Vec2> nextPos{"ImGuiNextWindowData", "PosVal"}, pivot{"ImGuiNextWindowData", "PosPivotVal"},
            nextSize{"ImGuiNextWindowData", "SizeVal"};
Enum hasPos{"ImGuiNextWindowDataFlags_", "ImGuiNextWindowDataFlags_HasPos"},
     hasSize{"ImGuiNextWindowDataFlags_", "ImGuiNextWindowDataFlags_HasSize"},
     always{"ImGuiCond_", "ImGuiCond_Always"},
     noInputs{"ImGuiWindowFlags_", "ImGuiWindowFlags_NoInputs"},
     noDecoration{"ImGuiWindowFlags_", "ImGuiWindowFlags_NoDecoration"},
     noBackground{"ImGuiWindowFlags_", "ImGuiWindowFlags_NoBackground"},
     noSave{"ImGuiWindowFlags_", "ImGuiWindowFlags_NoSavedSettings"},
     noFocus{"ImGuiWindowFlags_", "ImGuiWindowFlags_NoFocusOnAppearing"};
Fn<void(void*, const Vec2*, const Vec2*, uint32_t, float)> line{"?AddLine@ImDrawList@@QEAAXAEBUImVec2@@0IM@Z"};
Fn<void(void*, const Vec2*, uint32_t, const char*, const char*)> text{"?AddText@ImDrawList@@QEAAXAEBUImVec2@@IPEBD1@Z"};
Global<void*> textureManager{"?g_textureManager@@3PEAVTextureManager@@EA", Optional};
Field<void*> textures{"TextureManagerImpl", "m_pTextures", Optional};
Field<int> textureCount{"TextureManagerImpl", "m_numTextures", Optional};
Field<uint32_t> textureId{"Texture", "id", Optional};
Field<int> textureRefs{"Texture", "refCount", Optional};
Field<bool> atlassed{"Texture", "bAtlassed", Optional};
Field<Vec2> atlasMin{"Texture", "atlasCoordsMin", Optional}, atlasMax{"Texture", "atlasCoordsMax", Optional};
Field<char> textureName{"Texture", "fileName", Optional};
Field<std::byte> cmdHeader{"ImDrawList", "_CmdHeader", Optional};
Field<void*> cmdTexture{"ImDrawCmdHeader", "TextureId", Optional};
Fn<void(void*)> textureChanged{"?_OnChangedTextureID@ImDrawList@@QEAAXXZ", Optional};
Fn<void(void*, int, int)> reserve{"?PrimReserve@ImDrawList@@QEAAXHH@Z", Optional};
Fn<void(void*, const Vec2*, const Vec2*, const Vec2*, const Vec2*, uint32_t)> rectUv{
    "?PrimRectUV@ImDrawList@@QEAAXAEBUImVec2@@000I@Z", Optional};
size_t textureStride = 0;
struct HiddenItem {
    void* owner = nullptr;
    void* item = nullptr;
    bool originallyShown = false;

    void Hide(const DK2ML_API& api, void* guiOwner, void* current) {
        if (!current) return;
        if (owner != guiOwner || item != current) {
            owner = guiOwner;
            item = current;
            originallyShown = api.GuiIsShown(item) != 0;
        }
        if (api.GuiIsShown(item)) api.GuiShow(item, 0);
    }

    void Release(const DK2ML_API& api, const Field<void*>& field, bool restore) {
        if (restore && originallyShown && owner && owner == *gui && item == field(owner))
            api.GuiShow(item, 1);
        *this = {};
    }
};
HiddenItem menu, tooltip;
template<typename T>
bool Fits(const DK2ML_API& api, const char* name, const Field<T>& field, size_t width = sizeof(T)) {
    const auto size = api.GetTypeSize(name);
    return field.Offset() >= 0 && width > 0 && width <= size &&
        static_cast<size_t>(field.Offset()) <= size - width && field.Offset() % alignof(T) == 0;
}

bool DrawEquipmentIcon(void* draw, const char* image, Vec2 center) {
    if (!textureStride || !image || !*image || !*textureManager) return false;
    const auto* entries = static_cast<const std::byte*>(textures(*textureManager));
    const int count = textureCount(*textureManager);
    if (!entries || count <= 0 || count > 65536) return false;
    for (int i = 1; i < count; ++i) {
        const auto* record = entries + static_cast<size_t>(i) * textureStride;
        if (textureRefs(record) <= 0 || !textureId(record) ||
            std::strncmp(image, &textureName(record), 512) != 0) continue;
        const Vec2 lo{center.x - 24, center.y - 24}, hi{center.x + 24, center.y + 24};
        const Vec2 uv0 = atlassed(record) ? atlasMin(record) : Vec2{0, 0};
        const Vec2 uv1 = atlassed(record) ? atlasMax(record) : Vec2{1, 1};
        auto& id = cmdTexture(&cmdHeader(draw));
        void* prior = id;
        id = reinterpret_cast<void*>(static_cast<uintptr_t>(textureId(record)));
        textureChanged(draw);
        reserve(draw, 6, 4);
        rectUv(draw, &lo, &hi, &uv0, &uv1, 0xffffffffu);
        id = prior;
        textureChanged(draw);
        return true;
    }
    return false;
}

void DrawGrenadeGlyph(void* draw, const char* label, Vec2 center) {
    const bool canister = std::strstr(label, "Flash") || std::strstr(label, "Smoke") ||
                          std::strstr(label, "Stinger");
    const Vec2 round[]{{-6,-9},{-11,-4},{-11,5},{-6,10},{6,10},{11,5},{11,-4},{6,-9}};
    const Vec2 cylinder[]{{-6,-10},{6,-10},{8,-7},{8,8},{5,11},{-5,11},{-8,8},{-8,-7}};
    const auto& outline = canister ? cylinder : round;
    auto stroke = [&](Vec2 a, Vec2 b) {
        a.x += center.x; a.y += center.y;
        b.x += center.x; b.y += center.y;
        line(draw, &a, &b, 0xffffffffu, 1.7f);
    };
    for (size_t i = 0; i < std::size(outline); ++i)
        stroke(outline[i], outline[(i + 1) % std::size(outline)]);
    stroke({-3,-10},{-3,-15});
    stroke({-3,-15},{5,-15});
    stroke({5,-15},{8,-11});
    if (canister) stroke({-7,2},{7,2});
}
}

bool Validate(const DK2ML_API& api) {
    if (textureManager && Fits(api,"TextureManagerImpl",textures) && Fits(api,"TextureManagerImpl",textureCount) &&
        Fits(api,"Texture",textureId) && Fits(api,"Texture",textureRefs) && Fits(api,"Texture",atlassed) &&
        Fits(api,"Texture",atlasMin) && Fits(api,"Texture",atlasMax) && Fits(api,"Texture",textureName,512) &&
        Fits(api,"ImDrawList",cmdHeader,api.GetTypeSize("ImDrawCmdHeader")) &&
        Fits(api,"ImDrawCmdHeader",cmdTexture) && engine::ExecutableSymbol(textureChanged.Address()) &&
        engine::ExecutableSymbol(reserve.Address()) && engine::ExecutableSymbol(rectUv.Address()))
        textureStride = api.GetTypeSize("Texture");
    const bool fields = Fits(api, "GUIManager", guiWidth) && Fits(api,"GUI::Item",itemParent) &&
        Fits(api,"GUI::Item",localOrigin) && Fits(api,"GUI::Item",globalOrigin) && Fits(api,"GUI::Item",alignFlags) &&
        engine::ExecutableSymbol(updateMenuItem.Address()) &&
        Fits(api, "ActionWP_Client", action, api.GetTypeSize("sActionWP")) &&
        Fits(api, "sActionWP", actionOwner) && Fits(api, "sActionWP", actionTarget) &&
        Fits(api, "GameGUI", waypointMenu) && Fits(api, "GameGUI", humanTooltip) && Fits(api, "ImGuiContext", inFrame) &&
        Fits(api, "ImGuiContext", io, api.GetTypeSize("ImGuiIO")) && Fits(api, "ImGuiIO", display);
    if (!fields) {
        api.Log("first person refused: invalid floating menu or ImGui layout");
        return false;
    }
    for (const void* fn : {leftDown.Address(), rightDown.Address(), leftClick.Address(), rightClick.Address(),
                           leftDrag.Address(), rightDrag.Address(), openWaypointMenu.Address(), mapToGui.Address(),
                           begin.Address(), end.Address(), line.Address(), text.Address(), prepareAction.Address(),
                           updateEntityTooltip ? updateEntityTooltip.Address() : updateHumanTooltip.Address()}) {
        if (!engine::ExecutableSymbol(fn)) {
            api.Log("first person refused: invalid GUI or mouse function");
            return false;
        }
    }
    if (drawList) return engine::ExecutableSymbol(drawList.Address());
    viewportOverlay = engine::ExecutableSymbol(viewportDrawList.Address()) &&
        Fits(api, "ImGuiContext", imguiViewports, api.GetTypeSize("ImVector<ImGuiViewportP *>")) &&
        Fits(api, "ImVector<ImGuiViewportP *>", viewportCount) &&
        Fits(api, "ImVector<ImGuiViewportP *>", viewportData);
    if (viewportOverlay) {
        api.Log("FPS overlay: using viewport foreground draw list");
        return true;
    }
    const bool fallback = Fits(api, "ImGuiContext", currentWindow) && Fits(api, "ImGuiWindow", windowDraw) &&
        Fits(api, "ImGuiContext", nextWindow, api.GetTypeSize("ImGuiNextWindowData")) &&
        Fits(api, "ImGuiNextWindowData", nextFlags) && Fits(api, "ImGuiNextWindowData", posCondition) &&
        Fits(api, "ImGuiNextWindowData", sizeCondition) && Fits(api, "ImGuiNextWindowData", nextPos) &&
        Fits(api, "ImGuiNextWindowData", pivot) && Fits(api, "ImGuiNextWindowData", nextSize);
    if (fallback) api.Log("FPS overlay: using native transparent ImGui window");
    else api.Log("first person refused: FPS overlay layout unavailable");
    return fallback;
}

void* InteractionLayoutAddress() { return updateMenuItem.Address(); }

int BeforeInteractionLayout(DK2ML_Regs* regs, void*) {
    regs->scratch[0] = 0;
    auto* item = Arg<void*>(regs, 0);
    if ((!interactionOpen && !openingInteraction) || !item || !*gui || !*guiManager ||
        item != waypointMenu(*gui) || guiWidth(*guiManager) <= 0) return DK2ML_CALL_ORIGINAL;
    const auto* parent = itemParent(item);
    const Vec2 parentOrigin = parent ? globalOrigin(parent) : Vec2{};
    regs->scratch[0] = reinterpret_cast<uintptr_t>(item);
    if (positionedMenu != item) {
        positionedMenu = item;
        stockMenuOrigin = localOrigin(item);
    }
    regs->scratch[2] = alignFlags(item);
    alignFlags(item) = 0;
    localOrigin(item) = {guiWidth(*guiManager) * 0.24f - parentOrigin.x, -parentOrigin.y};
    return DK2ML_CALL_ORIGINAL;
}

void AfterInteractionLayout(DK2ML_Regs* regs, void*) {
    if (auto* item = reinterpret_cast<void*>(regs->scratch[0])) {
        alignFlags(item) = static_cast<uint32_t>(regs->scratch[2]);
    }
}

int BeginInteractionAnchor(DK2ML_Regs* regs, void*) {
    regs->scratch[0] = openingInteraction && *guiManager
        ? static_cast<uint64_t>(std::max(0, guiWidth(*guiManager))) : 0;
    return DK2ML_CALL_ORIGINAL;
}

void PlaceInteractionAnchor(DK2ML_Regs* regs, void*) {
    auto* point = Result<Vec2*>(regs);
    if (point && regs->scratch[0]) {
        *point = {static_cast<float>(regs->scratch[0]) * 0.24f, 0};
        interactionAnchorApplied = true;
    }
}

void HideWaypointMenu(const DK2ML_API& api) {
    auto* owner = *gui;
    if (!owner) return;
    menu.Hide(api, owner, waypointMenu(owner));
    HideEntityTooltip(api);
}

void HideEntityTooltip(const DK2ML_API& api) {
    auto* owner = *gui;
    if (owner) tooltip.Hide(api, owner, humanTooltip(owner));
}

bool IsFloatingHumanTooltip(const void* item) {
    return item && *gui && item == humanTooltip(*gui);
}

void ReleaseWaypointMenu(const DK2ML_API& api, bool restore) {
    if (restore && positionedMenu) {
        if (*gui && waypointMenu(*gui) == positionedMenu)
            localOrigin(positionedMenu) = stockMenuOrigin;
        positionedMenu = nullptr;
        interactionOpen = false;
    }
    menu.Release(api, waypointMenu, restore);
    tooltip.Release(api, humanTooltip, restore);
}

bool InteractionMenuOpen(const DK2ML_API& api) {
    if (!interactionOpen) return false;
    auto* menuItem = *gui ? waypointMenu(*gui) : nullptr;
    interactionOpen = menuItem && api.GuiIsShown(menuItem);
    if (!interactionOpen && positionedMenu) {
        if (menuItem == positionedMenu) localOrigin(menuItem) = stockMenuOrigin;
        positionedMenu = nullptr;
    }
    return interactionOpen;
}

bool OpeningInteraction() { return openingInteraction; }


bool OpenInteraction(const DK2ML_API& api, const void* actor, engine::Vec3 point, int waypointIndex) {
    if (!*gameInput || !*gui || !*potential || !engine::Finite(point)) return false;
    const auto origin = engine::origin(actor);
    if (std::hypot(point.x - origin.x, point.z - origin.z) > 2.0f ||
        std::abs(point.y - origin.y) > 2.0f) return false;
    if (!prepareAction(*gameInput, actor, &point, waypointIndex) || !*potential) return false;
    const auto* record = &action(*potential);
    if (actionOwner(record) != engine::entityId(actor) || actionTarget(record) == 0 ||
        actionTarget(record) == UINT32_MAX) return false;
    openingInteraction = true;
    interactionAnchorApplied = false;
    openWaypointMenu(*gui, *potential, static_cast<int>(defaultMenu.Get()));
    openingInteraction = false;
    api.Log("FPS interaction anchor: %s", interactionAnchorApplied ? "center-right" : "stock projection");
    interactionOpen = true;
    return InteractionMenuOpen(api);
}
static void DrawOverlay(void* client, const char* feedback, bool grenade, const char* image = nullptr) {
    auto* context = *imgui;
    if (!context || !inFrame(context)) return;
    const Vec2 size = display(&io(context));
    if (!(size.x > 0 && size.y > 0) || !std::isfinite(size.x) || !std::isfinite(size.y)) return;
    float x = 0, y = 0;
    if (!engine::ViewportCenter(client, size.y, x, y)) return;
    const bool needsWindow = !drawList && !viewportOverlay;
    void* draw = nullptr;
    if (needsWindow) {
        auto* next = &nextWindow(context);
        const int flags = nextFlags(next), pCond = posCondition(next), sCond = sizeCondition(next);
        const Vec2 oldPos = nextPos(next), oldPivot = pivot(next), oldSize = nextSize(next);
        nextFlags(next) = static_cast<int>(hasPos.Get() | hasSize.Get());
        posCondition(next) = sizeCondition(next) = static_cast<int>(always.Get());
        nextPos(next) = pivot(next) = {0, 0};
        nextSize(next) = size;
        const bool visible = begin("##OperatorCameraOverlay", nullptr, static_cast<int>(
            noInputs.Get() | noDecoration.Get() | noBackground.Get() | noSave.Get() | noFocus.Get()));
        nextFlags(next) = flags;
        posCondition(next) = pCond;
        sizeCondition(next) = sCond;
        nextPos(next) = oldPos;
        pivot(next) = oldPivot;
        nextSize(next) = oldSize;
        if (visible && currentWindow(context)) draw = windowDraw(currentWindow(context));
    } else if (drawList) {
        draw = drawList();
    } else {
        const auto* viewports = &imguiViewports(context);
        auto* entries = viewportData(viewports);
        if (viewportCount(viewports) > 0 && entries && entries[0])
            draw = viewportDrawList(entries[0], 1, "##OperatorCameraForeground");
    }
    if (!draw) {
        if (needsWindow) end();
        return;
    }
    if (!grenade) {
        const Vec2 left{x - 4, y}, right{x + 4, y}, top{x, y - 4}, bottom{x, y + 4};
        line(draw, &left, &right, 0xffffffffu, 1.0f);
        line(draw, &top, &bottom, 0xffffffffu, 1.0f);
        const Vec2 hint{16, size.y - 72};
        const Vec2 shadow{hint.x + 1, hint.y + 1};
        constexpr auto keys = "F10  Tactical    N  Planning    E  Interact    Ctrl  Vault    G  Grenade    B  Charge\n"
                              "1 / 2  Weapons    Z  Fire Mode    C  Crouch    Y / Shift+Y  Camera    [ / ]  Sensitivity";
        text(draw, &shadow, 0xff000000u, keys, nullptr);
        text(draw, &hint, 0xffffffffu, keys, nullptr);
    }
    if (feedback) {
        const Vec2 label = grenade ? Vec2{x - 3.5f * std::strlen(feedback), y * 1.73f} : Vec2{x + 12, y + 12};
        const Vec2 shadow{label.x + 1, label.y + 1};
        text(draw, &shadow, 0xff000000u, feedback, nullptr);
        text(draw, &label, 0xffffffffu, feedback, nullptr);
        if (grenade && !DrawEquipmentIcon(draw, image, {x, label.y - 29}))
            DrawGrenadeGlyph(draw, feedback, {x, label.y - 24});
    }
    if (needsWindow) end();
}
void Crosshair(void* client, const char* feedback) { DrawOverlay(client, feedback, false); }
void GrenadeStatus(void* client, const char* status, const char* image) { DrawOverlay(client, status, true, image); }
}
