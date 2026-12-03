# Project instructions

## Scope

Build a Windows x64 first-person and third-person direct-control plugin for Door Kickers 2 using DK2 Modloader. Follow [DEVELOPMENT_PLAN.md](DEVELOPMENT_PLAN.md) in milestone order. Keep engineering evidence in [ENGINE_REFERENCE.md](ENGINE_REFERENCE.md).

## Working tree

- Place project source, CMake configuration and mod metadata in the repository root. Keep reference repositories, Triview files and stock game files intact while developing.
- Use a small separation between engine bindings, hook/lifecycle glue, input, operator tracking and camera policy. Keep game object access on the game thread. Resolve bindings during plugin initialization. Access game objects only after the game creates them.
- Build x64 Release using MSVC and pinned DK2ML headers. Use the loader's registration and safe-hook API. Log failed compatibility checks and support diagnosis without per-frame logging.

## Evidence and compatibility

- Identify the executable and matching PDB by CodeView GUID/age and record the tested executable fingerprint. If using a symbol pack, validate that it identifies the same build and covers every required name.
- Resolve engine addresses, layout offsets and enumerators by name. Use the real decorated name for overloads and confirm the Microsoft x64 ABI, hidden return buffers and value layouts. Check section, aliasing, call order, thread and object lifetime before adding or changing a hook. Confirm the runtime behavior against the tested build.
- Abort startup on any required binding, loader API, layout or supported-build check failure. Keep callbacks inert until initialization succeeds. Optional dependency failure may disable its own feature when that feature has an independent activation gate.
- Track selected operators by validated identity and discard state on invalid selection, death or map change. Release input and restore camera state on explicit exit and suspend safely for menus or focus loss. Verify that the next session starts with fresh state.
- Record observations as source, PE/PDB, or runtime evidence. Label unresolved assumptions and verify them before they enter executable code.

## Provenance and validation

- Use Triview and Direct Control for behavioral and technical research. Write original source for their functionality. Reuse MIT-licensed DK2ML and Free Camera code where appropriate and retain notices. Track separately licensed dependencies and preserve their notices.
- Keep the game EXE, PDB, bulk symbol dumps, proprietary assets and third-party mod binaries out of project source and release packages.
- Run the DK2ML `symtest` dry run, then an offline game smoke test on a declared build. Test unsupported-build refusal and verify restoration of stock camera and input behavior. Document the exact outcome and keep runtime claims tied to completed tests.

## Current implementation

The [project README](README.md) documents the source build, install and uninstall scripts, and live acceptance checks. Run the provided scripts for plugin lifecycle changes. Keep DK2ML runtime installation separate from the plugin scripts.

## Movement changes

Keep direct path ownership, key intent and update throttling in Movement.cpp. Keep native path, entity, keyboard and speed bindings in MovementEngine.cpp. Use verified native path edits and scoped hooks. Validate that stock planning and input are usable after release and never discard a replacement stock route during cleanup.
