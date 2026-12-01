# MHGU Recompiled — Android

A native Android application for **Monster Hunter Generations Ultimate (MHGU)**. The game runs through a recompiled native runtime with Vulkan rendering and configurable touch/controller input. It is not a console emulator.

This is an Android-focused fork of [khorne-hub/gu-native](https://github.com/khorne-hub/gu-native), based on the MHGU Recomp project. It adds Android application integration, touch controls, graphics options, custom shaders, mod and cheat management, multiplayer integrations and diagnostic tools.

> **Required game version:** MHGU **1.4.0**. Cheat files must match build ID `FB08F1D20FD1204F`.
>
> **Bring your own game files.** No ROM, game executable, game assets, encryption keys or copyrighted game content is included.

## Contents

- [Device requirements](#device-requirements)
- [First launch and game files](#first-launch-and-game-files)
- [Current application menu](#current-application-menu)
- [Touch controls and controllers](#touch-controls-and-controllers)
- [Graphics, audio and performance](#graphics-audio-and-performance)
- [Custom GLSL shaders](#custom-glsl-shaders)
- [Mods, cheats and extra content](#mods-cheats-and-extra-content)
- [Forge 2.0.0 plugin support](#forge-200-plugin-support)
- [Multiplayer and lag compensation](#multiplayer-and-lag-compensation)
- [Saves, verification and the on-device builder](#saves-verification-and-the-on-device-builder)
- [Detailed Log and diagnostics](#detailed-log-and-diagnostics)
- [Build and download](#build-and-download)
- [Known limitations](#known-limitations)
- [Legal](#legal)

## Device requirements

The Android package is built for **arm64-v8a**.

- Android 9 or newer.
- A 64-bit ARM processor.
- A GPU driver that exposes the Vulkan features required by the renderer. The runtime checks Vulkan support during startup; Vulkan 1.2-capable drivers are required.
- Sufficient free storage for the app, game files, shader/pipeline caches, mods and saves.
- Touchscreen input. A Bluetooth or USB game controller is optional.

Actual graphics features depend on the GPU, Vulkan driver, memory capacity and Android version. An option appearing in the menu does not guarantee that every device supports it. When an optional feature or texture format is unavailable, the runtime may use a compatibility path or disable that feature.

## First launch and game files

1. Install the Android APK.
2. Open the app and choose the folder containing your own MHGU game files.
3. Grant the Android file-access permission requested by the app so it can read the selected game folder.
4. Use **Verify game files** from the System page to check the selected installation.
5. Start the game after verification reports that the required files are present.

The runtime targets MHGU **1.4.0**. The expected game data includes the corresponding RomFS update and shader package:

```text
nativeNX/system/app_shader/AppShaderPackage.mfx
```

Verification checks the selected files and reports missing, truncated, modified or version-mismatched data. It does not download copyrighted files or repair an installation by replacing game content. Obtain updates and game data through sources you are legally entitled to use.

Keep the game folder and save folder backed up before installing mods or changing files.

## Current application menu

The in-game settings interface has seven main pages:

| Page | Main contents |
| --- | --- |
| **Controls** | Touch layouts, button mapping, combined buttons, controller mapping and saved control profiles |
| **Graphics & Audio** | Resolution, render scale, upscaling, anti-aliasing, frame rate, HUD and sound |
| **Shader** | Installed GLSL shaders, live parameters, shader import and removal |
| **Multiplayer** | Local network, internet hubs, crossplay settings, chat, friends and lag compensation |
| **Mods & Cheats** | Mod load order, conflicts, cheats, additional content and Forge plugin information |
| **System** | App information, game folder, verification, save tools, log sharing and the on-device builder |
| **Credits & Licenses** | Project credits and third-party license notices |

Some runtime configuration fields are internal or are not separate top-level menu entries. This table describes the current in-game navigation.

## Touch controls and controllers

### Touchscreen controls

The touch interface provides configurable controls for hunting and menu navigation:

- Movement stick, camera drag, attacks, evade, guard, sheathe and menu controls.
- Weapon-aware ranged controls for aiming, firing, ammunition and special attacks.
- A separate menu pad for navigating game menus.
- Optional lock-on and target switching.
- Configurable touch opacity, button size, position, camera speed and camera smoothing.
- Floating-stick behaviour, vibration, long-press hiding and slide-between-buttons behaviour.
- A touch-layout editor for moving, resizing, showing, hiding and customizing buttons and HUD elements.
- Saved control profiles for alternative layouts.
- Custom button pictures: import PNG, JPG or WebP images and assign them to touch controls.

The layout editor can also reposition supported HUD elements. Layouts are saved in the app configuration and can be backed up with the app's data.

### Map Button

The optional **Map Button** appears during a hunt and toggles the in-game minimap between visible and hidden. It can be enabled or disabled in the touch-button list, then moved and resized with **Customize controls and HUD**. It is a separate control from the minimap itself and does not change map or quest data.

### 15 Combined Buttons

The app provides **15 configurable combined-button slots**. Each slot can trigger multiple game inputs together while held. Combined buttons can be assigned to supported touch controls or controller inputs. Their button combinations are configurable from the Controls settings.

### Controller support

A connected game controller can be configured through the controller-mapping page. The app supports configurable face-button presentation, editable mappings and combined-button bindings. Hardware input is handled separately from the touchscreen layout, so touch controls can be hidden while a controller is being used.

## Graphics, audio and performance

Graphics and performance options are exposed under **Graphics & Audio**. Available controls include:

- Display resolution, 3D render resolution, render scale, aspect ratio, field of view and HUD sizing.
- MSAA and FXAA options where compatible with the selected rendering path.
- FidelityFX Super Resolution 3.1 upscaling and supported frame-generation paths.
- Upscaler quality, sharpness and supported motion/reactive controls.
- Frame-rate limit, VSync, shader prewarming and runtime performance options.
- Low-end presets and individual controls for effects such as shadows, grass, particles, bloom and depth of field.
- Colour adjustments, HDR-related display handling where supported, PS1-style filtering and smooth-gradient rendering.
- Audio volume, background mute and reverb settings.

The renderer uses Vulkan. It probes device capabilities and logs relevant GPU features. Unsupported optional capabilities are not assumed to exist simply because the device uses a recent Android version.

### HUD Size and Text Outline

- **HUD Size** scales the game's quest HUD from 100% down to 60%, in 5% steps. The setting changes the overall HUD scale rather than individually resizing each HUD element.
- **Text Outline** adds a dark outline around quest dialogue and help-box lettering to improve readability over bright backgrounds. It does not outline every label or every piece of text in the game.

### Texture format compatibility

Some game textures use BCn or ASTC compression. When the GPU does not support the required format or view, the runtime can decode supported BCn/ASTC formats on the CPU and upload a compatible image. This is a compatibility fallback, not a performance improvement: it can increase CPU time, memory use and texture-upload work.

The runtime also includes texture upload workers, Vulkan resource tracking and NVN texture-slot protection. These systems are intended to improve robustness and make texture-related stalls or resource problems easier to diagnose. Their effect must be measured on the target device.

### Hunting Aids

The **Hunting Aids** page contains optional overlays that read game state and draw additional information over the game image:

- **Monsters always on the map** shows large monsters on the map from the start of a solo quest, as though they had been painted. In quests with other hunters, the map behaves as the game normally provides it.
- **Damage Numbers** displays the damage from each hit on a large monster. Numbers rise and fade after appearing. The page offers Small, Medium and Large sizes, plus White, Yellow, Red, Light Blue and Green colours. Numbers have a dark outline for contrast.
- **Monster Health Bars** displays a bar for each large monster with its name, remaining health and maximum health. A bar is dimmer while its monster is in another area. These bars also work in multiplayer and can be moved or resized with **Customize controls and HUD**.

These overlays are optional and do not alter the game's damage calculation or monster health values.

### Audio output timing

On Android, the audio output asks SDL for a 480-frame device buffer by default (10 ms at 48 kHz). The actual device period is queried at runtime; device behaviour can differ from the requested hint. Detailed Log records the requested hint and actual output period when available.

## Custom GLSL shaders

The **Shader** page manages custom **single-pass Vulkan GLSL fragment shaders**. It lists installed `.glsl` files, marks the active shader, allows shader selection, switches back to **Use built-in shader**, and exposes annotated live parameters. **Add shader file** opens the Android document picker and copies the selected shader into the app's `shaders/` directory. The Android source-file limit is 2 MiB. Shader changes are detected and hot-reloaded by the render thread without restarting the game.

The renderer expects Vulkan GLSL 450. A custom shader receives the final game image, including the 2D HUD, through `t`. The optional scene-depth sampler is `depthTex` at set 0, binding 1. When compatible HUD-mask capture is available, `hudMask` is bound at set 0, binding 3; its red channel marks HUD pixels. The renderer uses the mask to preserve the original HUD after the custom shader. If required capture data is unavailable for a frame, the renderer uses the original presentation path rather than risking a corrupted HUD.

Minimal shader example:

```glsl
#version 450
layout(set = 0, binding = 0) uniform sampler2D t;
layout(set = 0, binding = 1) uniform sampler2D depthTex; // optional scene depth
layout(set = 0, binding = 3) uniform sampler2D hudMask;  // optional HUD mask
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 o;

void main() {
    o = texture(t, uv);
}
```

- `t`: resolved game image, including the HUD (binding 0).
- `depthTex`: optional raw device depth, in the 0..1 range (binding 1). It is not linearized eye-space distance.
- `hudMask`: optional HUD mask (binding 3), red channel 1 for HUD and 0 for scene.
- `uv`: fullscreen texture coordinates.
- `o`: output pixel colour.
- Fragment entry point: `main`; source-file limit: 2 MiB.

Do not assume a particular camera near/far plane, forward/reversed-Z convention or depth availability in every scene. Camera near/far uniforms and a separate depth prepass are not provided. Depth-based effects must linearize device depth appropriately and should use `hudMask` to avoid sampling or blurring HUD pixels.

### Live shader parameters

Add comments to a GLSL file to expose up to 16 controls:

```glsl
#version 450
// @param saturation float 1.18 0.0 2.0 0.01 Saturation
// @param enabled bool 1 0 1 1 Enable effect
// @param quality int 2 1 4 1 Quality
```

Format:

```text
// @param <name> <type> <default> <minimum> <maximum> <step> <display label>
```

Supported types are `float`, `int` and `bool`. The app injects a parameter uniform block at **set 0, binding 2** and exposes each value in shader code as `PARAM_<name>`. Do not declare another resource at binding 2. Values are clamped to the declared range and applied through a uniform buffer without recompiling the shader. Per-shader values are stored in a sidecar file named `<shader>.params`. **Reset shader parameters** restores the defaults defined in the GLSL comments.

A compile or pipeline failure is logged and falls back to the built-in presentation shader. Custom GLSL replaces the built-in presentation filters in SDR. HDR output uses the native presentation path.

**Not supported:** ReShade `.fx`/`.fxh` effects and `.ini` presets, RetroArch slang shaders, multipass chains, arbitrary uniform reflection and shader include files.

More information: [GLSL shader guide](docs/USER_GLSL_SHADERS.md), [sample saturation shader](examples/glsl/saturation.glsl), and [MHGU World-style DoF shader](examples/glsl/mhgu_world_style_v5_3_dof_controls.glsl).

## Mods, cheats and extra content

### Mods

Import supported mod folders or ZIP archives containing `romfs`, `exefs`, `cheats` or native-NX content. Imported mods can be enabled, disabled and reordered. When multiple mods replace the same file, load order determines which copy takes precedence; the Mods page can report conflicts.

### Cheats

Import Atmosphère-style `.txt` cheat files and enable supported codes from the Cheats page. Cheat files must match MHGU 1.4.0 and build ID `FB08F1D20FD1204F`. Files for another build are not compatible and may be ignored.

### DLC and event content

The app provides an import path for additional content already present in a save or backup that belongs to the player. No DLC, event quests or other game content is supplied by this repository. Some raw content-import paths remain development-gated and are not part of the normal user flow.

### Android import flow

Cheat files, mod archives/folders, shader files, button images and save files are selected through Android's system document picker or the corresponding native Android import activity. Mod content is staged, validated and passed to the existing installer. The game folder and save folder use their dedicated folder-selection pages.

Only install mods, cheats and plugins from sources you trust. Cheats and executable patches can alter game state or affect multiplayer sessions. Use them only with the agreement of everyone in the session.

## Forge 2.0.0 plugin support

The runtime includes a **baseline Forge 2.0.0 integration**. It covers plugin loading/execution and selected graphics/runtime APIs, including NVN lifecycle callbacks, swap-chain texture access/registration, Vulkan ImGui texture access and additional ImDrawList wrappers.

Implemented Forge filesystem functions include:

- `forge_fs_fileExists`
- `forge_fs_openFile`
- `forge_fs_getFileSize`
- `forge_fs_readFile`
- `forge_fs_closeFile`

The filesystem calls use the game's own SDK and mounted filesystems. The runtime tracks files opened through the Forge API to help identify plugin file operations during a crash. Detailed Log can profile these calls per plugin without printing paths or file contents.

A compatibility alias for `forge_mem_getMainRoDataAddr` is also registered for plugins that import that spelling, including plugin builds such as the Weapon Tree mod. This only resolves that API name; it is not a blanket compatibility guarantee for every version of that plugin or every Forge API it may call.

This is not a guarantee that every Forge plugin or every Forge API is compatible. Plugins may depend on APIs that are not yet implemented. Native plugins can affect stability and execute code with the app's permissions; use only trusted plugins.

### Forge guest memory regions

| Region | Capacity | Purpose |
| --- | ---: | --- |
| Forge plugin region | 50 MiB | Plugin NRO images, data and BSS |
| Forge trampolines | 1 MiB | Original-function trampoline code |
| Forge stubs | 1 MiB | Interpreted ARM stubs |
| HLE heap | 26 MiB | Guest-visible allocations made by host-implemented HLE functions |

These regions occupy the existing 78 MiB span ending at `HEAP_BASE = 0x08000000`. The plugin region is a capacity limit, not memory that is committed in full at startup. The HLE heap uses a bump allocator, so allocations are not all returned for reuse. If it is exhausted, the runtime reports usage and the limit.

## Multiplayer and lag compensation

Multiplayer options include local-network play, internet hubs, supported crossplay modes, hub discovery, chat and friends features. Networking depends on compatible game versions and the selected backend.

The default internet hub is a community-operated service, not a service operated by this repository's maintainers. A hub server can see the connecting player's IP address. Review the online notice and connect only to servers you trust.

### Lag compensation

Lag compensation can be enabled or disabled under **Settings → Multiplayer → Hub → Lag compensation**.

The implementation is for the app's **native Local Play network**, including LAN sessions and the app's internet hubs. It shares locally confirmed melee, bow and bowgun hits with the game that owns the large monster, then applies eligible reports after validation against the owning player's hunt state. Detailed Log records reports queued, applied and discarded, queue pressure, malformed reports, trust checks and authority/readiness filtering.

Lag compensation is **not used for crossplay**; crossplay retains the original game's hit handling. The feature does not synchronize every damage source. Kinsects, phials, gunlance shells, thrown items, cannons and Palico attacks remain on the original path. For consistent behaviour, all participants in a native Local Play group should use builds with the same lag-compensation protocol.

**Small-monster synchronization is off by default.** Its implementation remains under investigation because small monsters may fail to attack players in some circumstances.

## Saves, verification and the on-device builder

- **Game folder:** select the directory containing your own game files.
- **Verify game files:** compare the selected installation against the files expected by this runtime. Verification reports problems; it does not supply replacement game content.
- **Save import/export:** import a save from a document picker and export a copy to a folder you choose. Before replacing an existing save, the app keeps a backup of the current save files.
- **Save folder:** select a folder that can be accessed by your preferred backup or synchronization workflow.
- **On-device game-code builder:** build the required game-code output on the Android device using the app's builder workflow. The builder can run as a foreground service and displays progress while it works.
- **App version and updates:** inspect the installed app version and check the repository's latest stable release from the System page.

Keep separate backups of important saves before importing or replacing them.

## Detailed Log and diagnostics

The shared `log.txt` includes the app/runtime version, session-relative timestamps, relevant startup information, settings that differ from defaults and configuration changes made during the session. Frame-interval summaries report p50, p90 and p99 intervals, the longest interval and the count of intervals over 100 ms.

Enable **Settings → System → Your game → Detailed log** before reproducing a problem. It is off by default. Detailed Log adds event-driven records and sampled subsystem summaries instead of writing a trace for every frame or network packet.

| Subsystem | What the log records |
| --- | --- |
| **Vulkan and textures** | Vulkan interval counters, GPU wait time, draw/dispatch activity, upload/hash work, BCn/ASTC CPU fallback and format capability probing |
| **NVN texture slots** | Texture/sampler allocations and frees, lock contention and wait time, live slots preserved, and texture registration state at slot release |
| **Android write-watch** | Active write-watch backend, renderer queries, changed pages returned and cumulative protection faults |
| **JIT** | Effective JIT state, generated blocks/instructions/bytes, arena resets and interpreter fallbacks |
| **Dispatch** | Slow-path cache misses and the split between second-way hits, HLE lookup and function-table lookup |
| **Forge plugins** | Per-plugin execution wall/CPU timing and per-plugin filesystem call counts, errors, bytes and timing |
| **High-FPS attack windows** | Hunter/monster attack-window alignment counts and adjustment categories |
| **Native Local Play lag compensation** | Reports queued/applied/discarded, damage totals, queue pressure, malformed reports, trust checks and owner/peer readiness decisions |
| **Audio** | Android sample-frame hint, actual device period, output queue target and existing periodic mix/queue statistics |
| **Input and display** | HID changes, Android input-loop summary, controller dispatch setup, accessibility setup, frame-cap and frame-generation display requests |
| **Imports and files** | Android import picker requests, save-journal commits/recovery/discards and filesystem failures |

Most new subsystem summaries use approximately 10-second windows. Vulkan's existing interval report runs approximately every 2 seconds; the Android input-loop summary runs every 60 seconds. Event-based records are emitted when a relevant state change or failure occurs. Some statistics only appear when the corresponding subsystem is active.

Detailed Log does not enable every experimental feature or force a GPU format. Its image-format capability probe is probe-only and does not change the game's selected texture format. The logging is intended for diagnosis, not as a benchmark guarantee or an optimization by itself.

Sensitive information is intentionally limited: Detailed Log summaries do not include raw lag-compensation payloads, credentials or private IP values. File profiling reports operation names and aggregated timings rather than file paths or contents. Ordinary error messages remain available even when Detailed Log is off.

When reporting a problem, reproduce it with Detailed Log enabled and use **Share log** from the System page. Include the steps that caused the issue and the approximate time in the log.

## Build and download

### Download

Use the repository's [Releases](../../releases) page for published Android APKs. Do not assume an APK from another fork or an older commit contains the same features as this branch.

### Android debug build

The repository includes a GitHub Actions workflow named **Build Android debug APK**. It builds the `arm64-v8a` Android package and uploads the APK as an artifact named:

```text
mhgu-android-arm64-debug
```

The artifact is temporary and has a 7-day retention period. This debug workflow requires the repository's Android signing secrets:

- `ANDROID_KEYSTORE_BASE64`
- `ANDROID_KEYSTORE_PASSWORD`
- `ANDROID_KEY_ALIAS`
- `ANDROID_KEY_PASSWORD`

The release workflow is separate. A signed public release is created only when its release workflow is explicitly run and the release tag matches `VERSION`.

### Source version

The repository-root `VERSION` file supplies the app's visible version and Android `versionName`. `VERSION_CODE` supplies the Android package version code and must increase for a published update. Current source values: **1.0.1.4** and version code **19**.

## Known limitations

- The runtime targets MHGU 1.4.0; game data and cheat compatibility are version-specific.
- Vulkan support and optional graphics features depend on the device and driver.
- CPU texture decompression is a compatibility fallback and can be slower than native GPU decompression.
- Forge 2.0.0 support is a selected API baseline, not full compatibility with every plugin.
- Lag compensation applies only to eligible large-monster hit reports in native Local Play. It does not cover all weapon damage sources or crossplay.
- Custom GLSL is single-pass Vulkan GLSL 450, with a 2 MiB source limit and a maximum of 16 annotated parameters.
- DLC/raw extra-content import paths may be restricted or experimental.
- A successful CI build does not replace testing on the intended Android device, GPU driver and legally obtained game files.

## Legal

You must supply your own copy of Monster Hunter Generations Ultimate and all game files required by the runtime. This repository does not distribute game code, ROMs, encryption keys or copyrighted game assets. Monster Hunter, Capcom and Nintendo are trademarks of their respective owners. This project is not affiliated with or endorsed by Capcom or Nintendo.
