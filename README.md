# DK2FPSOperator

First-person camera and direct control for Door Kickers 2: Task Force North. The plugin uses DK2 Modloader API 3 and accepts two audited Windows Steam 1.14 builds. Full FPS control for joining co-op players is experimental.

## Build and install

Install CMake and the Visual Studio C++ x64 build tools. From an x64 Native Tools Command Prompt, run:

```bat
cmake -S . -B build -G "NMake Makefiles" -DCMAKE_BUILD_TYPE=Release -DCMAKE_TRY_COMPILE_CONFIGURATION=Release -DCMAKE_MSVC_DEBUG_INFORMATION_FORMAT=Embedded
cmake --build build
copy /Y build\DK2OperatorCamera.dll mod\native\DK2OperatorCamera.dll
```

Install [DK2 Modloader](https://github.com/gabrweu/doorkickers-modloader/releases) separately. With Door Kickers 2 fully closed, open PowerShell in this repository and run:

```powershell
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File .\Install.ps1
```

For a non-default Steam library, pass the game directory with `-GameDir`. In the in-game Mods menu, enable **DK2FPSOperator (Local Test)** and disable other copies of the plugin. Fully quit and launch the game again through Steam. Use `Uninstall.ps1` to remove the local test copy. The installer preserves existing settings and checks the game executable fingerprint.

## Controls

| Input | Action |
| --- | --- |
| F10 | Toggle first-person view on the selected living operator |
| WASD / Shift / C | Move / sprint / toggle crouch |
| LMB / RMB / R / Z | Fire / hold to zoom / reload / switch between single fire and full auto |
| 1 / 2 | Select primary / secondary weapon |
| E / Ctrl | Open the interaction wheel / vault through a nearby opening or over a vaultable obstacle |
| G | Open or cancel native grenade targeting. RMB cycles types and LMB confirms. |
| B | Request detonation of all planted charges ready to fire on the refreshed Steam build |
| N / Space | Swap to paused tactical planning and back / resume the mission |
| Y / Shift+Y | Adjust and save the camera offset |
| Left / right bracket | Adjust and save mouse sensitivity |

## Development

- [Engine reference](ENGINE_REFERENCE.md) records verified symbols, engine behavior, tested builds and provenance.
- [Development plan](DEVELOPMENT_PLAN.md) records the milestones.
- Check the game directory's `dk2ml.log` for the loaded plugin version and startup diagnostics. Run the DK2 Modloader `symtest` dry run against the matching Steam installation, then verify behavior in a live mission.

The vendored DK2 Modloader headers and reused Free Camera code retain their MIT notices in [dk2ml/LICENSE](dk2ml/LICENSE) and [FreeCamera-LICENSE.txt](FreeCamera-LICENSE.txt).
