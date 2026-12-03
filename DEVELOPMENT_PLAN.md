# Development plan

Build an independently maintained Windows x64 DK2ML plugin. Start with the installed Steam 1.14 executable and its matching PDB. Keep Triview and Direct Control as references. Use the technical evidence in [ENGINE_REFERENCE.md](ENGINE_REFERENCE.md).

## Milestone 1. First-person camera on the selected operator

**Status:** The independently built plugin and installation scripts are in [project README](README.md). The Release build, DK2ML dry run, unsupported-build refusal and isolated installer tests passed. The user confirmed camera and mouse look worked in the local 0.1.0 mission. The same checks should be repeated for later releases. The implementation uses the verified pose and projection fields and a first-person view matrix written after the stock camera update. Animated eye placement and stock-renderer interactions remain live test items.

**Deliverable:** An independently compiled Release DLL that loads through DK2ML and attaches a first-person camera to the operator selected through the stock game UI. The mouse changes yaw and pitch. Native controls remain usable when the first-person session is inactive.

1. **Prove the bindings.** The audit built x64 Release `symtest` and verified the matching PDB, selected-human getter and core camera layouts. Build the loader and verify the complete plugin binding set as it takes shape. Check decorated ABI signatures and validate that the update hook targets the active main-thread camera. Inspect the 1.14 update and view-matrix paths for pose overwrites and projection ordering. Test with Triview, Direct Control and Free Camera disabled so the camera has one owner.
2. **Create the plugin.** Keep a CMake target and mod manifest in the repository root. Separate loader initialization, typed engine bindings, operator lookup, pointer sampling and camera-session state. Depend on pinned DK2ML headers and loader. Use an ordinary enabled mod and its `native` directory for distribution.
3. **Make activation fail closed.** Check loader API version and table size, the supported executable fingerprint and the required bindings before enabling callbacks. Check field sizes and containing layouts against validated symbol data. Log a specific failure and return a nonzero init status on incompatibility. Where registration is staged, leave callbacks inert until every required registration succeeds and disable any hook already enabled after a failure.
4. **Track the selected operator.** Start with a configurable F10 toggle. Read the stock selection through `g_pGameInput` and `GameInput::GetSelectedHuman`. Read its live pose only while the mission is valid. Check health, team, local ownership and eligibility. Retain entity identity only for the active session and drop it on map/state changes, unit death or selection change. Reacquire explicitly with the toggle.
5. **Apply mouse look and the camera pose.** Start with focus-gated Win32 cursor delta sampling using a client-area anchor, as supported by the reference. Reset the anchor on activation, resize and focus return. Seed yaw from the verified operator forward direction. Accumulate yaw, clamp pitch and reject nonfinite poses. Start with a documented standing eye-height setting relative to the unit origin. Use a camera-update safe hook at the verified final pose stage. Apply the camera basis and position, rebuild the view, and confirm the rendered eye and projection in a mission. Test whether the selected unit's own mesh obstructs the view before deciding if a local visibility change is needed.
6. **Restore stock control.** Release pointer ownership on menu, focus loss, replay, invalid target, map transition, and manual exit. On same-camera exit restore the affected stock camera state or use a verified stock restore path. On transitions discard cached state before touching another camera. Confirm pause, deployment and editor behavior before allowing activation there.

**Acceptance:** Build and run the `symtest` plugin dry run. In two offline missions, use stock selection to attach to either of two locally controlled operators, walk the operator via native planning, and verify that the camera follows. Check horizontal and vertical mouse look, pitch clamp and stable recenter after focus changes. Exercise deselection, death, pause, menus, alt-tab, mission restart and return to the main menu. Confirm stock selection and tactical camera are usable after release. Verify startup with the approved build and refusal with a mismatched build or missing required binding. Retain the tested build fingerprint and concise logs.

## Milestone 2. Direct operator movement

Operator Camera 0.2.0 submits short native routes from normalized camera-relative WASD input, scales the selected operator's stock waypoint travel distance and masks conflicting tactical shortcuts. It uses ownership checks to stop or yield on exit and stock path changes. The Release build and 1.14 DK2ML dry run passed. Live acceptance is pending. Version 0.1.0 is the rollback point.

## Milestone 3. Shoulder and tactical views

Implement independent first-person, shoulder and tactical camera policies over the same session. Verify shoulder offset, side switching, obstruction handling and clean mode transitions. Reuse camera mathematics and validated bindings. Verify coordinate conventions and scene collision before adding any ray query.

## Milestone 4. Aim and native interactions

Add aim, firing, reload, equipment and contextual interactions incrementally through verified native commands and ownership checks. Verify native line-of-sight, ammo rules, legal interaction range and planning handoff after each addition.

## Milestone 5. Release and update maintenance

Ship the plugin, original assets if any, required notices and supported-build instructions. Keep legacy builds, replay and co-op outside the initial release gate. For each future game update repeat symbol identity, ABI, hook ordering and live smoke tests before adding the fingerprint to the supported set.

## 0.2.1 FPS handling

The user confirmed 0.2.0 WASD and mouse look. 0.2.1 adds native body yaw independent of path heading, a configurable forward offset and a geometry check for that offset. Verify idle turning, strafe/backward facing, wall clearance, and simultaneous movement and mouse look in an offline mission. Keep 0.2.0 as rollback.

## 0.2.2 close-view controls

Live 0.2.1 evidence prompted changes to camera clearance and waypoint steering. 0.2.2 also adds the first-person UI filter, centered crosshair, native manual fire and reload, and configurable RMB zoom. Use the package test guide to validate open-ground and blocked movement, local model clearance, ammo and hit behavior, and restoration. Keep 0.2.1 for rollback.
