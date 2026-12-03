# Door Kickers 2 engine reference

Audit of local files on December 1, 2026. Paths below are relative to `C:\DK2-FPS-Development` unless an installed game path is given. **Source** describes what a checked-out project does. **PE/PDB** describes static evidence from a local executable or its symbols. **Package log** describes a recorded run supplied with Triview. Live camera behavior on the installed build is pending.

## 1. Triview loading and behavior

- `Triview-Original/README_EN.txt`, `docs/CONTROLS_EN.txt` and `release-manifest.json` identify a standalone Windows x64 launcher, `LaunchTriviewAssault.exe`, and companion payload `dk2_triview.dll`. The Workshop download distributes the package. The user explicitly runs its launcher.
- PE imports include `ShellExecuteW`, `CreateProcessW`, `OpenProcess`, `VirtualAllocEx`, `WriteProcessMemory` and `CreateRemoteThread`. Launcher strings name `LoadLibraryW`, a LoadLibrary thread wait/result and a missing-payload error. Together with the package's launcher and calibration documentation, this supports a launcher-to-game remote DLL load via LoadLibraryW. The full branch and startup timing for each launch option remain untraced.
- The bundled `LaunchDK2TriView.log` records a Steam URI launch attempt rejected at executable SHA-256 verification. The separate `dk2_triview.log` records DLL initialization on Steam 1.13 r17079, identity and hook-entry-byte checks, and successful MinHook initialization. The audited DLL export table has no `DK2ML_PluginInit`.
- The documented gameplay workflow is stock selection of a living friendly, F10 to take or release control, Space to resume and K to cycle tactical, shoulder and first-person views. N temporarily returns to planning. These are behavioral requirements for later design. The package does not establish exact camera transforms, input sampling, or operator eligibility internals.

## 2. Direct Control movement

**Source:** `Doorkickers2-DirectControl/direct_control.cpp`, especially `ReadMovementDirection`, `AddMovementLookahead`, `UpdateMovementPath`, `ClampMovementToPathfinder`, `HookedAdvanceAlongPath` and `HookedGetMoveSpeed`.

1. After the stock game input update, it polls WASD and normalizes diagonals in the X/Z plane. Q/E adds a lean intent. It tracks controlled client and server humans and a movement vector.
2. It builds a short hidden waypoint route ahead of the operator through the native path builder and reports changes through the native client path notification. It rebases on direction change, refreshes when the route lead is low and stops the route on release. A requested native vault/window action can hold the route temporarily.
3. Its waypoint-advance detour calls stock first. For the controlled client prediction and server paths it replaces the proposed horizontal displacement with an input-directed displacement clamped by pathfinder queries, preserving the stock output height. The route supplies native speed and animation. An additional detour covers the specific case where the route cursor is exhausted and stock speed returns zero despite held movement.
4. The source also contains a server-tick command path and custom co-op input events. Those introduce additional ownership, synchronization and version constraints. The first-person camera milestone has no dependency on them.

The launcher source in `loader.cpp` can use Steam or select an executable and load the companion DLL. The DLL installs build-specific detours from `Initialize`. Its executable check compares PE timestamp and image size. Its function RVAs, object layouts, detour boundaries and custom packet structures are local to the targeted build.

## 3. Era's Free Camera

**Source:** `doorkickers-freecamera/src/Freecam.cpp`, `src/game/Game.cpp` and `src/camera/`.

- Free Camera is a DK2ML plugin. It resolves camera methods, fields and globals by name. Its pre/post hooks surround `GameClient::UpdateCamera`. It alters orbit position and angles before stock processing and conditionally calls `Camera::UpdateViewMatrix` after post-update position corrections. `SetPos` writes both `Camera::m_pos` and `m_actualPos`. Related hooks manage stock pan/tilt, bounds, projection, and scripted camera moves.
- Mouse drag uses Win32 key state and screen cursor positions with a recenter anchor. It accumulates pointer displacement into view requests and gates interaction on focus, menus and UI state. This is a verified input precedent. No engine relative-mouse function is needed to propose the first experiment.
- It demonstrates the camera's X/Z ground plane and Y height convention, angle/pose handling, and a distinction between logical camera position and rendered eye. Validate the actual 1.14 final eye, angle signs and rebuild/projection order before claiming an FPS view. The editor and native developer freelook can already own the camera.
- Its follow tool is a custom selection path in `CameraFollow.cpp`. It projects visible human feet and an estimated head into the viewport, picks by cursor proximity, stores `Entity_Common::m_id` and resolves the human again later. For the first milestone, read the stock selection instead. Portrait-click hooks in `Freecam.cpp` manage camera moves rather than choosing the controlled unit.

## 4. Operator selection and input

- **Direct Control source:** polls Win32 `GetAsyncKeyState` for held keys and computes edges inside `UpdateDirectControl` after stock input. It fetches the input singleton, then calls the selected-human getter. Its comment warns the old in-game input update call may supply an arbitrary formal `this`; the hook must not assume that argument is the singleton. A short Tab cycles via the native method, a long Tab toggles control, and F6 also toggles. It gates on foreground/menu state and suppresses stock keyboard, map click, and selection actions when appropriate. `UpdateMouseAim` uses the in-game screen-to-map path for top-down aiming.
- **Current PE/PDB:** `g_pGameInput` is a `GameInput*` global. `GameInput::GetSelectedHuman() const` returns `const Human_Client*`. `CycleTrooperSelection(int)` returns void. `ChangeSelection(Entity_Client*)` takes the base client-entity pointer. Use a fresh getter result during the active map. Identify and validate the selected operator by entity identity, eligibility, and locally owned player slot before driving the camera.
- A camera session should own pointer sampling only while active, focused and in an allowed mission state. Flush accumulated deltas on acquisition and resume. Guard mouse ownership during menus and UI transitions. DK2ML's ImGui capture facility has a distinct purpose from a first-person pointer sampler.

## 5. Installed executable and debug symbols

Steam directory inspected at `C:\Program Files (x86)\Steam\steamapps\common\DoorKickers2`.

| Build evidence | Verified result |
| --- | --- |
| Installed root EXE | x64, file version 1.0.14.0, SHA-256 `4b453c079e52102fd4598de86855b374d290059bd30b82a8e7f73168df518e40` |
| Installed root PDB | EXE RSDS and PDB GUID agree at `D9CA2045-8856-4164-A1BF-4CF9D44BE492`. EXE, PDB info and DBI ages all equal 2. |
| Archived `v1.13` EXE | 1.0.13.0, SHA-256 `001777ad7842a9c0b4d9f1e669f15e43d644c09536a78009491ddc378c423c01`, an exact match to Triview's manifest. It has a distinct RSDS GUID and age 3. |
| Archived `v1.12` EXE | PE timestamp and image size match the Direct Control source gate. |
| Other symbols | A second PDB exists under `runtime_win32`. No PDB or DK2ML symbol pack was found alongside the archived x64 EXEs. The project `Game-Backup` directory was empty. |

The installed PDB's DBI symbol-record stream contains 28,599 public records. The following are verified named entries, grouped by role. This is a focused inventory for the mod. A public name proves availability in the symbol data. Call-site semantics, thread, object lifetime and runtime effects require independent evidence.

| Role | Present in the 1.14 publics |
| --- | --- |
| Camera | `GameClient::UpdateCamera(int)`, `Camera::UpdateViewMatrix()`, `Camera::SetProjectionPerspective(float,float,float,float,float)`, `GameClient::SetFreelook(bool)` |
| Projection | `GameClient::ConvertScreenToMapCoords(float,float) const` returning `Vector3` by value, `Math::ProjectToScreen` returning `Vector2` by value |
| Selection and input | `g_pGameInput`, `GameInput::GetSelectedHuman`, `CycleTrooperSelection`, `ChangeSelection`, `Update(int)`, `CheckKeyboardEvents()`, `UpdateCameraControls(int)`, `UpdateMouseScrollPan(int)`, `PointerState::m_buttonsDown` |
| Client and GUI | `g_pGameClient`, `Human_Client::typeList`, `GameGUI::IsAnyMenuOpened() const`, `GameGUI::Profiles_Clicked` |
| Movement and commands | `Path::AddToPath`, `Waypoints::AdvanceAlongPath`, `Human_Client::NotifyServerOfPathModification`, `Human_Client::DeletePathFromIndexOnward`, `Path::DeletePathFromIndexOnward`, `Human_Server::CreateQueueCommand` |

The public-symbol scan found no standalone entries under the exact names `Camera::CollideWithBounds`, `GameClient::ConvertMapToScreenCoords` or `Human_Server::GetMoveSpeed`. The first two already have alternate paths in Free Camera for 1.13. Absence from publics alone does not establish why a method is absent. Under the Microsoft x64 ABI, a by-value vector return may require a hidden return buffer. Decode decorated names and check actual callers before binding any callable.

### Layouts verified with DK2ML symtest

Built the checkout's x64 Release `symtest` with MSVC 19.44 and ran it against the installed Steam directory. The tool selected the x64 layouts where the PDB contains multiple definitions. The sizes below are audit observations. Resolve the fields by name at runtime.

| Type | Size and fields checked |
| --- | --- |
| `Camera` | 376 bytes. `m_pos`, `m_actualPos`, `m_rotAngles` and `m_impulse` are 12-byte `Vector3` fields. `m_matView` is a 64-byte `Matrix`. `m_fov` is a 4-byte float. `m_beautyMode` is a bool and `m_beautyAngles` is a `Vector3`. |
| `GameClient` | Embedded `m_camera`, `m_server`, `m_freelook`, plus `m_state` and `m_flags`. `GameClient::Server::clientIndex` is a 4-byte integer and `GameClient::sFreelook::bEnabled` is a bool. |
| `GameInput` | 448 bytes. `m_selectedEntityId` is a 4-byte integer. Prefer the verified getter for selection. |
| `Entity_Common` | 240 bytes. `m_id`, `m_origin`, `m_forward`, `m_health` and `m_pTemplate` are present. |
| `Human_Client` and `Human_Template` | `m_ownerMask` is a 4-byte `eNetworkMask`. The template has `type` (`eHumanType`) and `isVIP` (bool). |

`symtest --find` also found `GameInput::GetSelectedHuman`, `GameInput::Update`, `GameClient::UpdateCamera` and `Camera::UpdateViewMatrix` without overload or folding annotations. Its exact-name searches confirmed the three absences listed above. The enum queries confirmed `GameClient::eCGameState::CGAMESTATE_RUNNING` and `eHumanType::HUMAN_GOODGUY`. This validates the symbols and layouts for the first prototype. It leaves final camera ownership, the rendered pose and input lifecycle for in-game verification.

## 6. DK2 Modloader boundary

**Source:** local DK2ML 2.0.2, API 3. See `include/dk2ml.h`, `include/dk2ml.hpp`, `docs/for-agents/`, `loader/core/DllMain.cpp` and `loader/plugins/Plugins.cpp`.

The installed 1.14 EXE imports `dbghelp.dll`. The game-side DK2ML proxy forwards system exports and loads adjacent `dk2ml.dll`. The loader initializes symbols and plugins on the game main thread at executable entry. It discovers x64 DLLs exporting `DK2ML_PluginInit` in enabled mods' `native` directories and in `mods_native`. Native loading is subject to the loader's consent and current config. A matching PDB is preferred. Supported symbol packs provide the same lookup API and check executable identity, including CodeView GUID/age, image metadata and code hash.

Use the loader for named functions, globals, fields, sizes and enums, main-thread lifecycle events, pre/post hooks, focus/menu queries, options, logs, and later replay data. It can host camera and input adapters without the reference launchers. Gameplay selection, pose correctness, collision, native commands and movement are game interfaces whose contracts must be established separately. Hook fault containment limits some plugin failures and cannot undo state already written.

## 7. Version-specific dependencies

Triview's executable hash gate and hook-entry checks tie it to its precise 1.13 build. Direct Control's 1.12 PE gate protects addresses, object offsets and detour lengths that may change on any rebuild. Compare Free Camera's 1.13-oriented fallback paths against 1.14 before using its camera behavior. Across all builds, validate the loader ABI separately from game symbol identity, layouts, calling convention and hook order.

## 8. Reuse and licensing

| Component | Current compatibility and reuse |
| --- | --- |
| Triview 0.3.129 | Steam 1.13 build 27000359, exact EXE hash, plus DLL-side hook entry checks. Its rights notice identifies CombatMission and grants no general open-source license. Use documented behavior as reference and write original implementation. |
| Direct Control | Archived 1.12 matches its PE gate. Source uses hardcoded RVAs, offsets and detour lengths. No license or copying grant was found in the supplied checkout. Treat its implementation as reference until permission is established. |
| Era's Free Camera | MIT in `LICENSE`, copyright 2026 gabriel. The manifest targets game version 113. Its named bindings and conditional paths are useful, with each dependency rechecked on 1.14. Preserve MIT notices in reused code or distributions. |
| DK2 Modloader | MIT in `LICENSE`, copyright 2026 gabriel. Loader API/struct sizes and game ABI/layout are separate compatibility axes. Vendored MinHook has its own BSD-style license and HDE notices in the dependency tree. |
| Triview third-party material | Bundled notices cover MinHook/HDE, SafetyHook, Zydis/Zycore and identified CC0 photographs. These permissions apply to the individually licensed material. No Triview code or asset is necessary for milestone 1. |

Keep proprietary binaries, assets, PDBs and bulk symbol dumps local. Never bind by an RVA copied from a previous build. A supported build requires a matched symbol source, validated required bindings and a known runtime contract for each feature.

## 9. Milestone 1 implementation evidence

The 1.14 disassembly confirms that `GameClient::UpdateCamera` calls both `Camera::UpdateViewMatrix` and `Camera::SetProjectionPerspective` before returning. The view routine builds a row-major matrix using the logical camera position, and projection uses negative view depth and vertical degrees. Its perspective arguments are width, height, vertical FOV, near plane and far plane. The stock call reads dimensions from the third and fourth members of `GameClient::m_viewport`.

The compiled plugin resolves those layouts by name. It applies original first-person view math in the update post-hook, uses native perspective projection, and restores the stock pose, view and optics before the next update or when suspending on focus/menu changes. Its executable gate was tested against the approved image and a changed image that retained matching symbols. See [My-FPS-Mod/README.md](My-FPS-Mod/README.md) for file locations, configuration and manual acceptance checks.

## 10. Steam 1.14 native operator movement

The 1.14 PDB supplies `Human_Client::m_path`, `Path::m_waypoints`, the point list and waypoint cursor, and `Human_Server::m_waypoints`. The corresponding type sizes are 184 bytes for Path, 88 bytes for Waypoints, 24 bytes for List<Vector3>, and 84 bytes for sActionWP. The 1.14 stock path drawing call in GameClient::Update passes a Human_Client, coordinates, a modified range and action output storage to Path::AddToPath. It then calls Human_Client::NotifyServerOfPathModification with the modified range. Native Human_Client::DeletePathFromIndexOnward both edits the path and submits the stock deletion event.

The call inside Human_Server::Update to `Waypoints::AdvanceAlongPath` passes the by-value Vector3 by pointer under the x64 ABI and passes the float travel distance in argument slot 2. The hook filters by the matching server human's waypoint object and the mod's currently owned route. The same advance routine is also called by stock movers and recursively, so a global speed override would affect unrelated entities.

`GameInput::CheckKeyboardEvents` uses InputMap::JustDown and `GameInput::UpdateCameraControls` uses InputMap::IsDown. Disassembly confirms reads from the 256-byte Keyboard key state arrays. The plugin hides the WASD slots only inside those calls. The matched PDB also supplies typed client/server human lookup and the native pause predicate. Local authority is required. See the [implementation and test guide](My-FPS-Mod/README.md) for path ownership, remaining conflicts and acceptance scenarios.

## 11. Steam 1.14 first-person facing and camera clearance

Disassembly shows two calls from Human_Server::Update to Entity_Common::SetForward, and SetForward calls Entity_Common::SetTransform with the current origin. 0.2.1 scopes the replacement direction to the verified selected Human_Server update and reapplies yaw after stock rotation if the operator is alive. No older-build orientation RVA or synthetic look command is used.

The PDB resolves GameCommon::m_pCollisionWorld, the 56-byte CollisionWorld::sRaycastParams and the 48-byte CollisionWorld::sRaycastResult. The native client actor update itself uses that world and CollisionWorld::RaycastClosestHit. 0.2.1 validates the local representations against selected PDB field offsets and resolves COL_WORLD and COL_SOLID by name. The check limits the forward camera offset. It does not attempt an animated head pose or volume collision. The Human_Client layouts expose aim and head direction and bone sampling exists on the server, but the audit found no verified head-only render suppression API.

## 12. 0.2.2 live evidence and newly validated interfaces

The 0.2.1 log consistently sampled zero forward offset and a 1.700-unit eye setting while body yaw tracked the mouse. The user screenshot shows model geometry in the view and a floating operator equipment panel. The installed INI lacks ForwardOffset, so it did not disable that feature. The older log does not identify the clearance branch. 0.2.2 records it and adds a native planar fallback.

The stock 1.14 movement call takes a by-value Vector3 via pointer and an output Vector3 reference in argument 4. The scoped post-hook aligns the actual stock travel budget with the rendered view intent, then tests the proposed point and segment with the named Pathfinder functions. The movement-block and damage-area flags come from the matching PDB. This preserves native height and avoids writing directly to the actor origin.

The 1.14 PDB names GameGUI::m_pHumanTooltip, GameGUI::m_pWaypointMenu, the six mouse routing handlers, ImGui::GetForegroundDrawList and ImDrawList::AddLine. The separate HumanTooltip and waypoint menu fields are hidden in first person while the rest of the HUD remains enabled. ImGui FRAME is dispatched in the loader's ImGui::Render pre-hook.

Disassembly of Human_Server::CmdFirearmShoot shows it forwards its equipped Firearm, a native elevated origin, and an aim direction to Firearm::Fire. The manual-shot hook substitutes only the direction argument of that synchronous request. Stock AI reload call sites establish the CreateQueueCommand ABI: the FIREARM_RELOAD enum, ProcessCmdFirearmReload callback, ActionDummy interrupt callback, and zero i2 for the ordinary reload path. Equipment type and ready states are resolved by name.

The 1.14 closest-hit implementation uses sRaycastParams::ignoreEntity to address a collision-table entry. A stock Human_Client::TakeDamage ray loads this argument from Entity_Common::m_collisionEntityIndex. The old plugin passed m_id. The replacement uses the selected client's collision index or the matching server actor's index for a server scene fallback.

## 13. Client shoulder pose

Steam 1.14 Human_Client::Update interpolates m_sourceAimDirection and m_targetAimDirection into m_aimDirection. It similarly interpolates the head pair, then consumes the resulting directions when updating animation transforms. This separate channel explains why the 0.2.2 server body heading and crosshair-aligned shot could coexist with shoulders facing elsewhere. 0.2.3 scopes a horizontal override of the four verified client inputs to the selected actor's update and restores their original values afterwards.

## 14. Steam 1.14 December 2 executable refresh

The refreshed x64 EXE has SHA-256 9847F612B2CCD97F98A0D8DCDDFDBAE53E23BC24AD6531DB8C5E56B8B0A93B90 and matching PDB GUID 89E376E1-BE6C-42A1-8B2C-E94E867605B2 age 1. The refresh moves the native waypoint advance into Human_Server::UpdateWaypointsMove and moves view rebuild under Camera::Update. The monitored camera and actor entry points remain present. It removes the public Human_Server::CmdFirearmReadyAim and ImGui foreground helper. Operator Camera 0.2.5 uses Firearm::ReadyAim, which stock code calls in the refresh, and a native transparent ImGui window when the foreground helper is unavailable. Both audited images retain exact executable gates.

## 15. 0.2.6 wall routes and interaction

The refreshed Steam 1.14 disassembly confirms GameInput::UpdatePotentialActionWaypoint receives the acting human, a by-value Vector3 passed by pointer and the waypoint index. It calls ActionWP_Client::GetClosestInteractibleTarget and stores the returned target ID in the potential action. The plugin checks the native owner and target and opens GameGUI::OpenWaypointMenu only for a nearby crosshair hit and an explicit E press. The refreshed weapon-ready path remains Firearm::ReadyAim. Faster movement scales the named native advance argument.

## 16. 0.2.7 locomotion and menu separation

The refreshed 1.14 Human_Client::OnNewStateReceived calls GetAnimsFromState. Disassembly shows the selector compares sHumanState::moveDir with Entity_Common::m_forward and selects native walk_b, strafe_l, or strafe_r branches. The plugin temporarily supplies camera heading for this selection and for the named DirectionInterpolator vectors in m_fwdLagged. GameGUI::UpdateEntityTooltip calls UpdateHumanTooltip for the entity status card. This entry point is suppressed during first person without suppressing the E-initiated waypoint menu.

## 17. 0.2.9 wall slide and stock grenade visualization

A short native collision probe supplies the wall normal used to project horizontal motion. The route controller and verified native pathfinder then handle navigation and step clearance. This targets repeated route churn at wall contact seen in the 0.2.8 live log.

The 1.14 PDB identifies the native potential action, ChangeAction/UpdateVisuals/RemoveVisuals, OnGrenadeTargetMoved, and the render-options fields for RenderPaths. The refreshed build enables the native plan pass only around the owned grenade preview and uses the named native action fields for the confirmed throw. The existing door-menu capture uses the verified GameInput grenade-target drag state and the same target-changed function. Wheel distance changes are applied before that stock function recalculates its trajectory.

## 18. 0.3.0 native server movement scope

The December 2 Human_Server::UpdateWaypointsMove checks the point count and current index before invoking Waypoints::AdvanceAlongPath, and then calls the stock DoCollisions routine. The scoped hook supplies a validated temporary point list only during the call and restores the stock route afterwards. This bypasses player route submissions while retaining the native update. It is distinct from writing the actor's position.

ActionWP_Client::UpdateVisuals calls GameInput::OnGrenadeTargetCreated, which enters STATE_CAPTURED_GRENADE_TARGET_DRAG when m_grenadeTargetRequested is set. G now uses that capture request and delegates aiming and confirmation to the same stock function used by the menu. The target-changed hook adds only wheel distance adjustment.

## First-person locomotion pose (0.3.3)

Human_Server::Net_SerializeStateWrite on the refreshed executable gates movement speed on the waypoint count, cursor and CmdMovementIsStanding. Restoring a temporary route after UpdateWaypointsMove can leave the client with an idle state while the authoritative actor advances. Human_Client::OnNewStateReceived takes a const sHumanState reference and calls GetAnimsFromState. The plugin passes a scoped copy with moveDir and moveSpeed drawn from the displacement around the collision-resolved step. Zero displacement and stale samples use the native state.

The existing client aim and head interpolation inputs now include camera pitch. Lower-body facing stays horizontal. The native selector remains responsible for walk, strafe and backpedal animations.

## Shared horizontal aim (0.3.4)

Both audited Steam 1.14 Human_Server::Net_SerializeStateWrite implementations read DirectionInterpolator::current from Human_Server::m_aimDirection and m_headDirection and write atan2(x,z) as 32-bit angles. The plugin supplies the selected local operator's FPS yaw for these two fields only during native serialization and restores the original server values on return. There is no vertical component in these two serialized angles. No packet layout or replay reader changes are required by this hook. Replay consumption and co-op observer behavior still require live validation. The 0.3.3 displacement-driven animation input remains a local client correction.

## Shared walking and stock grenade targeting (0.3.5)

The refreshed Human_Client snapshot decoder derives moveDir from entity displacement. The matching writer gates its native speed field on route count, cursor and standing state. The plugin supplies smoothed measured movement speed and, when needed for an empty or one-point route, a scoped list during snapshot serialization. It keeps the route cursor and standing check and restores the list and speed before the scope returns. The prior local sHumanState copy is removed.

G uses the stock ActionWP_Client::OnChangeAction and RequestActionWaypointCreation sequence used by the native waypoint menu. GameInput::Captured_GrenadeTargetDrag receives the first-person camera for its cursor map projection. The right-button edge consumed by the stock cancel branch is masked during capture so FPS can cycle slots through OnChangeAction. The native left-button release continues to finalize the action. The grenade overlay reads quantity and equipment image from the matching native templates. The optional icon path reuses loaded Texture entries and atlas UVs with the verified ImGui OpenGL draw backend.

## Grenade marker handoff and native lower-body pose (0.3.6)

The live 0.3.5 log records a slot change from 12 to 13 followed 4 ms later by FPS ending because the selected operator was unavailable. The grenade slot change can replace the selected target marker. FPS now retains the original operator identity during a short bounded marker handoff. The native captured drag handler treats a right-button down edge as cancellation. FPS supplies that edge for G cancellation and scopes the original bit around the native call.

The local pose override leaves the lower-body DirectionInterpolator and GetAnimsFromState under stock control. The upper-body aim fields and shared snapshot walking speed remain active. The grenade HUD uses a line-drawn fallback icon when the installed stock texture is unavailable to the draw list.

## Stable locomotion input (0.3.7)

The refreshed client snapshot decoder forms moveDir from consecutive position samples when native moveSpeed is nonzero. The live 0.3.6 log contains nonzero and zero displacement samples under nearly identical sideward intent. The plugin now supplies the owning client's stock state handler with a scoped state copy containing filtered collision-resolved direction and speed. A 100 ms hold bridges short gaps in displacement while movement is requested. Released input supplies an idle state. The stock animation selector and lower-body interpolation remain active. This addresses an observed input inconsistency. Live validation is needed to determine whether it fully explains the visible shake.

## Locomotion playback phase (0.3.8)

In the refreshed Human_Client::SetPrimaryAnimation disassembly, the active-clip branch tests the fifth argument before calling sRunningAnimation::Reset at time zero. Clip changes take a separate branch. The plugin clears the restart argument for local FPS walk, strafe and run clip requests and logs sampled clip names and counts. The 0.3.7 log shows stretches of consistent direction and speed, so the new diagnostics distinguish clip reselection from same-clip restart requests. The visual cause and outcome remain subject to a live check.

## Grenade capture restart (0.3.9)

Changing the type on an active ActionWP_Client could replace the marker while native pointer capture still referred to the old target. The plugin now uses native cancellation to finish the previous capture and calls the same stock action creation sequence used by G to start the next slot. The camera and equipment HUD are held during the bounded handoff. Inventory cycling wraps through carried grenades with a positive quantity. Left-click remains under native capture after the new marker is ready.

## Native interaction anchor and clip boundaries (0.3.10)

On the refreshed executable, GameGUI::OpenWaypointMenu calls ConvertMapToGUICoords and consumes its Vector2 result before updating the item origin and opening it. The plugin adjusts that hidden-result buffer only during its scoped E-initiated open call. GUIManager dimensions use centered coordinates, so the new anchor is width times 0.24 and Y zero. This uses the native layout path that supplies both rendering and hit testing.

The 0.3.9 live trace contains 22 primary clip changes in one half-second window. The refreshed direct movement client now uses a stable cardinal selection direction in the current entity-forward basis. Actual server displacement still determines locomotion speed and idle, collision and shared snapshot behavior stay on the existing paths.

## Render-time camera anchor and menu projection (0.3.11)

GameClient::UpdateGame can call UpdateCamera before UpdateEntitites. The plugin samples operator origin again in a safe pre-hook on GameClient::Render and updates the FPS view matrix when that origin changed. Input and shared movement are still handled at their existing entry points. Diagnostic output records the sample difference.

ConvertMapToGUICoords uses the GUI and client globals. The refreshed OpenWaypointMenu call does not establish a reliable incoming this register for that calculation. The scoped FPS open is the authority for replacing the native return buffer. A diagnostic reports whether the center-right anchor was applied.
0.3.12 corrects native animation speed units. In UpdateWaypointsMove the path advance distance is m_moveSpeed multiplied by elapsed milliseconds directly. The game multiplies m_moveSpeed by 1000 separately for m_avgMoveSpeed. SetPrimaryAnimation uses the supplied snapshot speed to scale playback. Both local and serialized animation now use displacement divided by elapsed milliseconds.
ActionWP_Server::ActionGrenade uses state 1 while waiting for the matching projectile. It then writes the fuse deadline to sActionWP::state and returns incomplete. DK2FPSOperator 0.3.27 lets that native call finish first, then returns complete to the waypoint driver for the controlled FPS operator when the state changes to the deadline.


### Grenade locomotion in 0.3.30

The 0.3.29 Steam runtime log recorded projectile detection at 00:01:21.141 and the next direct movement at 00:01:23.021. The earlier post-release timer did not resolve the lock. In the refreshed Steam 1.14 disassembly, Human_Server::CmdQueueGrenadeThrow enqueues a movement stop, grenade equip, throw, weapon equip, and movement resume. Human_Server::ProcessCmdMovementToggle sets and clears MOVEFLAG_STAND. Human_Server::UpdateWaypointsMove checks that state through CmdMovementIsStanding and advances the native route only when movement is permitted.

The refreshed-build direct movement backend now recognizes a started ACTION_THROW_GRENADE waypoint in the controlled operator's server list. An additional started action vetoes this exception. During the selected operator's direct movement call only, the plugin permits the step despite the throw waypoint and saves, clears, and restores MOVEFLAG_STAND. The game retains responsibility for creating the projectile, completing its throw action, restoring the equipped weapon, and resuming tactical movement. Direct movement logs include whether the grenade exception was active and the observed displacement. Both Steam symbol dry runs passed. The original Steam image lacks the native per-tick binding and uses its stock route fallback.
