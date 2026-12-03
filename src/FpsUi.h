#pragma once
#include "Engine.h"

namespace fps_ui {
void* InteractionLayoutAddress();
int BeforeInteractionLayout(DK2ML_Regs*, void*);
void AfterInteractionLayout(DK2ML_Regs*, void*);
extern dk2ml::Fn<void(void*, const void*)> leftDown, rightDown;
extern dk2ml::Fn<void(void*, const void*, const engine::Vec3*)> leftClick, rightClick, leftDrag, rightDrag;
extern dk2ml::Fn<void(void*, const void*, int)> openWaypointMenu;
extern dk2ml::Fn<void*(const void*, void*, const engine::Vec3*)> mapToGui;
int BeginInteractionAnchor(DK2ML_Regs* regs, void*);
void PlaceInteractionAnchor(DK2ML_Regs* regs, void*);
extern dk2ml::Fn<void(void*)> updateEntityTooltip;
extern dk2ml::Fn<void(void*)> updateHumanTooltip;
bool IsFloatingHumanTooltip(const void* item);
bool Validate(const DK2ML_API& api);
void HideWaypointMenu(const DK2ML_API& api);
void HideEntityTooltip(const DK2ML_API& api);
void ReleaseWaypointMenu(const DK2ML_API& api, bool restore);
bool OpenInteraction(const DK2ML_API& api, const void* actor, engine::Vec3 point, int waypointIndex);
bool InteractionMenuOpen(const DK2ML_API& api);
bool OpeningInteraction();
void Crosshair(void* client, const char* feedback);
void GrenadeStatus(void* client, const char* status, const char* image);
}
