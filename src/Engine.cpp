#include "Engine.h"
#include <bcrypt.h>
#include <cmath>
#include <string>

namespace engine {
using namespace dk2ml;
Global<void*> client{"g_pGameClient"}, editor{"g_pEditor"};
Field<uint32_t> flags{"GameClient", "m_flags"};
Enum running{"GameClient::eCGameState", "CGAMESTATE_RUNNING"},
     restart{"GameClient::eCGameFlags", "CGAMEFLAG_RESTART_MAP"},
     exitMap{"GameClient::eCGameFlags", "CGAMEFLAG_EXIT_MAP"},
     replaying{"GameClient::eCGameFlags", "CGAMEFLAG_REPLAYING"},
     modelViewer{"GameClient::eCGameFlags", "CGAMEFLAG_MODEL_VIEWER"};
Fn<void(void*, int)> update{"?UpdateCamera@GameClient@@AEAAXH@Z"};
Field<Vec3> position{"Camera", "m_pos"}, actualPosition{"Camera", "m_actualPos"}, angles{"Camera", "m_rotAngles"};
Field<bool> beauty{"Camera", "m_beautyMode"};
Field<float> fov{"Camera", "m_fov"}, farPlane{"Camera", "m_farPlane"};
Field<Matrix> view{"Camera", "m_matView"};
Field<uint32_t> entityId{"Entity_Common", "m_id"};
Field<Vec3> origin{"Entity_Common", "m_origin"}, forward{"Entity_Common", "m_forward"};

Fn<void(void*, float, float, float, float, float)> projection{"?SetProjectionPerspective@Camera@@QEAAXMMMMM@Z"};

namespace {
Global<void*> input{"g_pGameInput"}, gui{"g_pGameGUI"};
Fn<const void*(const void*)> selected{"?GetSelectedHuman@GameInput@@QEBAPEBVHuman_Client@@XZ"};
Field<std::byte> camera{"GameClient", "m_camera"};
Field<Matrix> projectionMatrix{"Camera", "m_matProjection"};
std::array<Field<float>, 6> otherOptics{
    Field<float>{"Camera", "m_nearPlane"}, Field<float>{"Camera", "m_left"},
    Field<float>{"Camera", "m_right"}, Field<float>{"Camera", "m_bottom"},
    Field<float>{"Camera", "m_top"}, Field<float>{"Camera", "m_aspectRatio"}
};
Field<std::array<int,4>> viewport{"GameClient", "m_viewport"};
Field<std::byte> server{"GameClient", "m_server"}, freelook{"GameClient", "m_freelook"},
                 deploySlots{"GameGUI", "m_deploySlots"};
Field<int> slotCount{"List<GameGUI::sDeploySlot *>", "m_elements"}, clientIndex{"GameClient::Server", "clientIndex"},
           team{"Human_Template", "type"};
Field<bool> freeEnabled{"GameClient::sFreelook", "bEnabled"}, vip{"Human_Template", "isVIP"};
Field<uint32_t> owners{"Human_Client", "m_ownerMask"};
Field<float> health{"Entity_Common", "m_health"};
Field<const void*> humanTemplate{"Entity_Common", "m_pTemplate"};
Enum friendly{"eHumanType", "HUMAN_GOODGUY"};

bool ApprovedImage(const wchar_t* directory) {
    constexpr std::array<unsigned char, 32> expected{
        0x4b,0x45,0x3c,0x07,0x9e,0x52,0x10,0x2f,0xd4,0x59,0x8d,0xe8,0x68,0x55,0xb3,0x74,
        0xd2,0x90,0x05,0x9b,0xd3,0x0b,0x82,0xa8,0xe7,0xf7,0x31,0x68,0xdf,0x51,0x8e,0x40};
    constexpr std::array<unsigned char, 32> refreshed{
        0x98,0x47,0xf6,0x12,0xb2,0xcc,0xd9,0x7f,0x98,0xa0,0xd8,0xdc,0xdd,0xfd,0xba,0xe5,
        0x3e,0x23,0xbc,0x24,0xad,0x65,0x31,0xdb,0x8c,0x5e,0x56,0xb8,0xb0,0xa9,0x3b,0x90};
    std::wstring path(directory);
    path += L"DoorKickers2.exe";
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    std::array<unsigned char, 32> digest{};
    bool ok = BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) >= 0 &&
              BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0) >= 0;
    std::array<unsigned char, 32768> buffer{};
    while (ok) {
        DWORD count = 0;
        ok = ReadFile(file, buffer.data(), static_cast<DWORD>(buffer.size()), &count, nullptr) != FALSE;
        if (!ok || count == 0) break;
        ok = BCryptHashData(hash, buffer.data(), count, 0) >= 0;
    }
    ok = ok && BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0) >= 0;
    if (hash) BCryptDestroyHash(hash);
    if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
    CloseHandle(file);
    return ok && (digest == expected || digest == refreshed);
}

template <typename T>
bool Fits(const DK2ML_API& api, const char* type, const Field<T>& field, size_t width = sizeof(T)) {
    const size_t size = api.GetTypeSize(type);
    const int offset = field.Offset();
    return offset >= 0 && width <= size && static_cast<size_t>(offset) <= size - width &&
           static_cast<size_t>(offset) % alignof(T) == 0;
}

bool InExecutableSection(HMODULE image, const void* function) {
    auto* base = reinterpret_cast<const std::byte*>(image);
    auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    auto* sections = IMAGE_FIRST_SECTION(nt);
    auto address = reinterpret_cast<uintptr_t>(function);
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        auto start = reinterpret_cast<uintptr_t>(base) + sections[i].VirtualAddress;
        if ((sections[i].Characteristics & IMAGE_SCN_MEM_EXECUTE) && address >= start &&
            address - start < sections[i].Misc.VirtualSize) return true;
    }
    return false;
}
}

bool ExecutableSymbol(const void* address) {
    auto image = GetModuleHandleW(L"DoorKickers2.exe");
    return image && InExecutableSection(image, address);
}

bool Validate(const DK2ML_API& api) {
    if (api.GetGameVersion() != 114 || !ApprovedImage(api.GetGameDir())) {
        api.Log("unsupported executable: requires the audited Steam 1.14 SHA-256");
        return false;
    }
    if (!ResolveAll(&api)) return false;
    HMODULE image = GetModuleHandleW(L"DoorKickers2.exe");
    if (!image || !InExecutableSection(image, update.Address()) ||
        !InExecutableSection(image, projection.Address()) || !InExecutableSection(image, selected.Address())) {
        api.Log("engine function outside the game's executable sections");
        return false;
    }
    bool layouts = api.GetTypeSize("Camera") == 376 &&
        Fits(api,"GameClient",camera,api.GetTypeSize("Camera")) && Fits(api,"GameClient",flags) && Fits(api,"GameClient",viewport) &&
        Fits(api,"GameClient",server,api.GetTypeSize("GameClient::Server")) &&
        Fits(api,"GameClient",freelook,api.GetTypeSize("GameClient::sFreelook")) &&
        Fits(api,"GameClient::Server",clientIndex) && Fits(api,"GameClient::sFreelook",freeEnabled) &&
        Fits(api,"GameGUI",deploySlots,api.GetTypeSize("List<GameGUI::sDeploySlot *>")) &&
        Fits(api,"List<GameGUI::sDeploySlot *>",slotCount) &&
        Fits(api,"Camera",position) && Fits(api,"Camera",actualPosition) && Fits(api,"Camera",angles) &&
        Fits(api,"Camera",beauty) && Fits(api,"Camera",fov) && Fits(api,"Camera",farPlane) && Fits(api,"Camera",view) &&
        Fits(api,"Entity_Common",origin) && Fits(api,"Entity_Common",forward) && Fits(api,"Entity_Common",entityId) &&
        Fits(api,"Entity_Common",health) && Fits(api,"Entity_Common",humanTemplate) &&
        Fits(api,"Human_Client",owners) && Fits(api,"Human_Template",team) && Fits(api,"Human_Template",vip);
    layouts = layouts && Fits(api,"Camera",projectionMatrix);
    for (const auto& field : otherOptics) layouts = layouts && Fits(api,"Camera",field);
    if (!layouts) api.Log("required 1.14 layout failed size/alignment checks");
    return layouts;
}

void* Camera(void* owner) { return owner ? &camera(owner) : nullptr; }

bool TacticalMission(void* owner) {
    const auto unavailable = restart.Get() | exitMap.Get() | replaying.Get() | modelViewer.Get();
    return owner && *gui && !*editor && !(flags(owner) & unavailable) && !freeEnabled(&freelook(owner)) &&
           slotCount(&deploySlots(*gui)) == 0;
}

const void* SelectedOperator(void* owner) {
    const void* actor = *input ? selected(*input) : nullptr;
    if (!actor || !std::isfinite(health(actor)) || health(actor) <= 0) return nullptr;
    const void* definition = humanTemplate(actor);
    int index = clientIndex(&server(owner));
    if (!definition || index < 0 || index >= 32 || !(owners(actor) & (uint32_t{1} << index)) ||
        team(definition) != friendly.Get() || vip(definition)) return nullptr;
    return actor;
}

bool Viewport(void* owner, float& width, float& height) {
    const auto& vp = viewport(owner);
    width = static_cast<float>(vp[2]);
    height = static_cast<float>(vp[3]);
    return width > 0 && height > 0;
}

bool ViewportCenter(void* owner, float displayHeight, float& x, float& y) {
    float width = 0, height = 0;
    if (!Viewport(owner, width, height)) return false;
    const auto& vp = viewport(owner);
    x = static_cast<float>(vp[0]) + width * 0.5f;
    y = displayHeight - (static_cast<float>(vp[1]) + height * 0.5f);
    return true;
}

CameraState SaveCamera(void* cam) {
    CameraState state{position(cam), actualPosition(cam), angles(cam), beauty(cam), view(cam),
                      projectionMatrix(cam), {fov(cam), farPlane(cam)}};
    for (size_t i = 0; i < otherOptics.size(); ++i) state.optics[i + 2] = otherOptics[i](cam);
    return state;
}

void RestoreCamera(void* cam, const CameraState& state) {
    position(cam) = state.position;
    actualPosition(cam) = state.actualPosition;
    angles(cam) = state.angles;
    beauty(cam) = state.beauty;
    view(cam) = state.view;
    projectionMatrix(cam) = state.projection;
    fov(cam) = state.optics[0];
    farPlane(cam) = state.optics[1];
    for (size_t i = 0; i < otherOptics.size(); ++i) otherOptics[i](cam) = state.optics[i + 2];
}

Matrix FirstPersonView(Vec3 eye, float yaw, float pitch) {
    constexpr float radians = 0.01745329252f;
    const float sy = std::sin(yaw * radians), cy = std::cos(yaw * radians);
    const float sp = std::sin(pitch * radians), cp = std::cos(pitch * radians);
    // Native view layout is row-major [R | -R*eye], with visible points at negative Z.
    // Construct world-Y yaw and camera-local pitch independently.
    const Vec3 right{cy, 0, -sy}, up{sy * sp, cp, cy * sp}, back{sy * cp, -sp, cy * cp};
    const auto translate = [&](Vec3 axis) { return -(axis.x * eye.x + axis.y * eye.y + axis.z * eye.z); };
    return {right.x, right.y, right.z, translate(right),
            up.x, up.y, up.z, translate(up),
            back.x, back.y, back.z, translate(back),
            0, 0, 0, 1};
}

bool Finite(Vec3 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
}
