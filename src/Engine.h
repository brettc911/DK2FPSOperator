#pragma once
#include <windows.h>
#include <array>
#include <cstdint>
#include "dk2ml.hpp"

namespace engine {
struct Vec3 { float x, y, z; };
using Matrix = std::array<float, 16>;


extern dk2ml::Global<void*> client;
extern dk2ml::Global<void*> editor;
extern dk2ml::Field<uint32_t> flags;
extern dk2ml::Enum running, restart, exitMap, replaying, modelViewer;
extern dk2ml::Fn<void(void*, int)> update;
extern dk2ml::Field<Vec3> position, actualPosition, angles;
extern dk2ml::Field<bool> beauty;
extern dk2ml::Field<float> fov, farPlane;
extern dk2ml::Field<Matrix> view;
extern dk2ml::Field<uint32_t> entityId;
extern dk2ml::Field<Vec3> origin, forward;
struct CameraState {
    Vec3 position, actualPosition, angles;
    bool beauty;
    Matrix view, projection;
    std::array<float, 8> optics;
};

CameraState SaveCamera(void* camera);
void RestoreCamera(void* camera, const CameraState& state);
Matrix FirstPersonView(Vec3 eye, float yaw, float pitch);
extern dk2ml::Fn<void(void*, float, float, float, float, float)> projection;

bool Validate(const DK2ML_API& api);
bool ExecutableSymbol(const void* address);
void* Camera(void* owner);
bool TacticalMission(void* owner);
const void* SelectedOperator(void* owner);
bool Viewport(void* owner, float& width, float& height);
bool ViewportCenter(void* owner, float displayHeight, float& x, float& y);
bool Finite(Vec3 value);
}
