# MHGU Recompiled — Android & Windows PC

A native recompiled runtime for **Monster Hunter Generations Ultimate (MHGU)**, with Android and Windows PC front ends, Vulkan rendering, configurable input, mods, shaders, multiplayer integrations and diagnostics. This is **not a console emulator**.

This repository is a fork of [KHORNE's gu-native](https://github.com/khorne-hub/gu-native), which builds on [MHGU Recomp by Rokk (Morerokk)](https://github.com/morerokk/MHGURecomp). The Android app and Windows PC runtime share the recompiled game/runtime code, while their platform-specific input, packaging and build workflows differ.

> **Required game version: MHGU 1.4.0.** Cheat files must match build ID `FB08F1D20FD1204F`.
>
> **Bring your own game files.** This repository does not include the game executable, game data, ROM, encryption keys, DLC, event quests or other copyrighted game content. Each player supplies legally obtained files and builds the game-code library for their own installation.

**Current source version:** `1.0.1.5` · **Android versionCode:** `20` · [Changelog](CHANGELOG.md)

## Contents

- [Platforms and requirements](#platforms-and-requirements)
- [First launch and game files](#first-launch-and-game-files)
- [Application features](#application-features)
  - [Touch controls, controllers and keyboard/mouse](#touch-controls-controllers-and-keyboardmouse)
  - [Graphics, audio and performance](#graphics-audio-and-performance)
  - [Texture formats and BC decoding](#texture-formats-and-bc-decoding)
  - [Custom GLSL and ReShade](#custom-glsl-and-reshade)
  - [Mods, cheats and additional content](#mods-cheats-and-additional-content)
  - [Forge 2.0.0 plugins](#forge-200-plugins)
  - [Multiplayer and lag compensation](#multiplayer-and-lag-compensation)
  - [Saves, verification and game-code builders](#saves-verification-and-game-code-builders)
- [Detailed Log and reporting problems](#detailed-log-and-reporting-problems)
- [Builds and downloads](#builds-and-downloads)
- [Known limitations](#known-limitations)
- [Credits and licenses](#credits-and-licenses)
- [Legal](#legal)

## Platforms and requirements

### Android

- **Android 9 (API 28) or newer.**
- **64-bit ARM device (arm64-v8a).**
- Vulkan-capable GPU and driver. The runtime checks for the Vulkan functionality it requires; **Vulkan 1.2 support is required at runtime**.
- Enough free storage for the APK, game files, game-code build output, shader/pipeline caches, mods and saves.
- Touchscreen is supported. A Bluetooth or USB game controller is optional.

### Windows PC

- **64-bit Windows (x86-64)** and a Vulkan-capable GPU/driver.
- Keyboard and mouse are supported; a compatible game controller can also be configured.
- The PC package contains the runtime and its required redistributable files, but **does not contain the MHGU game-code library**. Each player builds `mhgugame.dll` from their own game files using the PC builder or the supplied build tools.
- XeSS-SR is a Windows-only optional upscaler and needs the matching `libxess.dll` plus the Microsoft Visual C++ Redistributable (x64). If it cannot start or the device is unsupported, the runtime falls back to FSR 3.1.

Actual graphics features depend on the GPU, Vulkan driver, available memory and platform. A menu option does not guarantee that the current device supports it. Unsupported optional features may fall back or be disabled; check the log for the detected capability and reason.

## First launch and game files

### Android

1. Install the APK and open the app.
2. Select the folder containing your own MHGU game files when prompted.
3. Grant the requested Android storage access so the app can read the selected folder.
4. Use **Verify game files** from the System page.
5. Build the required game-code output through the on-device builder when prompted, then launch the game.

### Windows PC

1. Download and extract the Windows PC package from its GitHub Actions artifact (see [Builds and downloads](#builds-and-downloads)).
2. Run `MHGU.exe`.
3. Select the folder containing your own game files and run **Verify game files**.
4. Build `mhgugame.dll` using the PC builder when prompted, then launch the game.

The first builder run may download its Python and Zig toolchain. This builder output is specific to the game version and runtime interface; do not copy a game-code library built for another version or another runtime build.

### Required game data

The runtime targets **MHGU 1.4.0**, including the matching RomFS update and shader package:

```text
nativeNX/system/app_shader/AppShaderPackage.mfx
```

Verification checks the selected installation and reports missing, truncated, modified or version-mismatched files. It does not download, replace or repair copyrighted game content. Obtain game files and updates only from sources you are legally entitled to use.

Back up the game folder and save folder before installing mods, importing saves or replacing files.

## Application features

The in-game interface is organized around these main pages:

| Page | Main functions |
| --- | --- |
| **Controls** | Touch layout, button mapping, controller mapping, combined buttons and saved control profiles |
| **Graphics & Audio** | Display/render scale, upscaling, anti-aliasing, frame rate, HUD, colour, performance and sound |
| **Shader** | Built-in renderer, custom GLSL shaders, ReShade effects and INI presets |
| **Multiplayer** | Local network, internet hubs, crossplay settings, chat, friends and lag compensation |
| **Mods & Cheats** | Mod installation/load order, conflicts, cheats, additional content and Forge plugin information |
| **System** | Game folder, verification, save tools, app version/updates, log sharing and the game-code builder |
| **Credits & Licenses** | Project credits and third-party license notices |

Some settings appear inside a page or subpage rather than as separate top-level entries. Available controls can differ between Android and Windows.

### Touch controls, controllers and keyboard/mouse

The Android touch interface provides hunting and menu-navigation controls, including:

- Movement stick, camera drag, attacks, evade, guard, sheathe, item-bar and menu controls.
- Weapon-aware ranged controls such as aim, fire, ammunition and special attacks.
- A separate menu pad, optional lock-on and target switching.
- Optional **Map Button** to show/hide the in-game minimap during a hunt.
- Adjustable button size, position and opacity, camera speed/smoothing, vibration, floating-stick behaviour and other touch options.
- **Customize controls and HUD** to move, resize, show or hide supported touch controls and HUD elements.
- Custom touch-button pictures imported from PNG, JPG or WebP files.

The game buttons on the touchscreen can be enabled or hidden individually where the layout exposes them. The optional Map Button is separate from the game's minimap and does not change quest or map data.

The app provides **15 configurable combined-button slots**. A combined button can press multiple supported game inputs together while held and can be assigned to supported touch controls or controller inputs.

Bluetooth/USB game controllers can be mapped independently of the touchscreen layout. The settings include face-button presentation and configurable bindings. On Windows, keyboard and mouse controls can also be remapped; clicking the game window captures the mouse for camera movement, and the configured release key returns it to the desktop.

### Graphics, audio and performance

Graphics options are exposed under **Graphics & Audio**. Depending on the platform and driver, settings include:

- Display resolution, 3D render scale, aspect ratio, field of view, UI anchoring and HUD size.
- MSAA and FXAA modes.
- FSR 3.1 temporal upscaling, with quality modes, sharpness and supported motion/reactive controls.
- An optional FSR 4 route where a compatible Windows AMD driver or supported external FidelityFX loader is available. This route is conditional and may fall back to FSR 3.1.
- XeSS-SR on Windows PC where its DLL, runtime and GPU/driver requirements are met.
- Frame generation where the selected platform and render path support it.
- Frame-rate limit, VSync, shader prewarming and performance options.
- Low-end presets (**On**, **Toaster** and **Brick**) plus individual controls such as shadows, grass, effects and bloom.
- Colour adjustments, HDR-related display settings where supported, PS1-style filtering and smooth-gradient rendering.
- Audio volume, background mute and reverb settings.

**HUD Size** scales the game's quest HUD from 100% down to 60% in 5% steps. **Text Outline** adds a dark outline to supported quest dialogue and help-box lettering; it does not outline all text in the game.

#### ReShade HUD protection

**ReShade does not affect the HUD** is an optional, off-by-default mode that attempts to run ReShade on the scene before the game draws the HUD. It is a draw-order heuristic, not a pixel mask or a guarantee for every scene/frame. If the pre-HUD setup cannot be used, the runtime may fall back to ordinary present-time ReShade, where the presented image can already contain the HUD.

For validation, disable **FSR** and the **PS1 colour filter**. HDR10 and frame-generation presentation bypass the native ReShade executor and should also be disabled while testing this feature. Depth-dependent effects additionally need a valid scene-depth image. See the [ReShade guide](docs/USER_RESHADE_GUIDE.md#hud-protection) for the route, fallback behaviour and the log records to inspect.

#### Texture formats and BC decoding

The game uses compressed texture formats including BCn and ASTC. When native BC texture sampling is unavailable, the renderer attempts a Vulkan compute decoder for **BC1–BC5** and uploads the decoded image. If the compute pipeline, device limits, descriptor allocation or transient buffers prevent that path, the CPU decoder remains the fallback. **BC6H and BC7 remain CPU-decoded**; ASTC fallback is also unchanged.

Decoded images use more memory than their compressed source. GPU compute decoding is a compatibility path, not a promise of faster loading on every GPU. Performance and correctness depend on the device and driver. Detailed Log can report the chosen path, fallback reason, bytes, CPU decode timing and GPU compute timing when queue timestamps are supported.

The renderer also uses texture upload workers, Vulkan resource tracking, NVN texture-slot protection and an LRU cache for CPU-decoded texture data. The decoded-data cache is not a cache of Vulkan images and does not cache BC1–BC5 compute-decoder output.

### Custom GLSL and ReShade

The **Shader** page has GLSL and ReShade manager tabs. A separate renderer selector chooses **Built-in**, **GLSL** or **ReShade**. Selecting one custom renderer switches away from the other; the last selected shader/preset remains saved for later.

#### GLSL

Custom GLSL shaders are **single-pass Vulkan GLSL 450 fragment shaders**. The app imports a `.glsl` source file through Android's document picker or the platform's file picker, stores it in the shader directory and hot-reloads changes without restarting the game. The source file limit is **2 MiB**.

The basic interface is:

- `t`, set 0/binding 0: resolved game colour image, including the game's 2D HUD.
- `depthTex`, set 0/binding 1: optional raw device-depth input when a compatible scene-depth image is available. It is not linear eye-space depth.
- `uv`: fullscreen texture coordinates.
- `o`: output pixel colour.
- Fragment entry point: `main`.

A GLSL effect applied to `t` also changes HUD pixels; the GLSL path does not provide a separate HUD mask or automatic HUD restoration. Depth availability and depth convention can vary by scene. Do not assume fixed camera near/far values or forward/reversed-Z without validating the source.

The runtime supports up to **16 live parameters per shader** using the full annotation form:

```glsl
// @param saturation float 1.18 0.0 2.0 0.01 Saturation
// @param enabled bool 1 0 1 1 Enable effect
// @param quality int 2 1 4 1 Quality
```

The injected values are accessed as `PARAM_<name>` through a uniform block at set 0/binding 2. Values are saved in a per-shader `.params` sidecar file and can be reset to the defaults declared in the source. For exact syntax and a complete interface example, read the [GLSL user guide](docs/USER_GLSL_SHADERS.md).

**GLSL example:** [`mhgu_world_style_v5_2_nodof.glsl`](examples/mhgu_world_style_v5_2_nodof.glsl). This is a manually configurable shader: its guarded `#define` defaults are edited/overridden in the source and then recompiled. Its short `//@group` / `//@param` comments are descriptive; they are **not** the runtime's live-slider annotation format.

A GLSL compile or pipeline failure is logged and falls back to the built-in presentation shader. Custom GLSL replaces the built-in presentation filters in SDR; HDR output uses the native presentation path.

### ReShade: import shader packs and presets

ReShade has two separate parts:

- **Shader pack**: the files that make the effects work, such as `.fx` effects, `.fxh` include files and image textures.
- **Preset**: an `.ini` file that chooses which effects are enabled and stores their settings.

A preset does not contain the effects or their image files. Import the complete shader pack first, then import the preset that refers to it.

#### 1. Import the shader pack ZIP

In **Shader → ReShade → Library**, import the shader pack's `.zip`. The app creates a folder using the ZIP filename (without `.zip`) and keeps the folders inside the archive in their original positions.

For example, imagine the ZIP is named `MyPack.zip` and its contents are:

```text
MyPack.zip
├── Shaders/
│   ├── ColorGrade.fx
│   └── Common.fxh
└── Textures/
    ├── ColorLUT.png
    └── BlueNoise.dds
```

After import, the app stores it like this:

```text
shaders/
├── library/
│   └── MyPack/                 ← created from MyPack.zip
│       ├── Shaders/
│       │   ├── ColorGrade.fx
│       │   └── Common.fxh
│       └── Textures/
│           ├── ColorLUT.png
│           └── BlueNoise.dds
└── presets/
```

The important point is that **the ZIP's internal folders are not flattened or renamed**. If the ZIP already contains an extra top-level folder, that folder is kept too. For example, a ZIP containing `MyPack/Shaders/ColorGrade.fx` will install as `library/MyPack/MyPack/Shaders/ColorGrade.fx`. Use the folder tree shown by the ZIP when writing the preset path.

Import the ZIP rather than importing only one `.fx` file when that effect uses other `.fxh` files or textures. A ZIP can contain the effect, its includes, images and a preset together. If it contains exactly one ReShade preset `.ini` at the ZIP root, the app also copies and selects that preset automatically. If the preset is inside a subfolder, or the ZIP contains more than one root-level preset, import the intended `.ini` separately under **Presets**.

#### 2. Import the preset INI

In **Shader → ReShade → Presets**, import the preset's `.ini` file. It is saved separately under:

```text
shaders/presets/MyPreset.ini
```

The preset tells the app:
- which technique names to enable;
- which `.fx` file provides each technique;
- the parameter values for those effects;
- optional folders to search for effects and textures.

The file names in the preset must match the effect files installed in **Library**. Do not rename or flatten the shader pack after importing it.

### Multiple shaders in one preset

One ReShade preset can enable several effects at the same time. The example below uses your current [`MHGU_ReShade.ini`](examples/MHGU_ReShade.ini) and shows how a multi-effect INI is structured. It enables four effects from two shader packs:

- MXAO and ADOF from `qUINT-master`.
- WatchDogs Tonemapping and Clarity from `gshade-shaders`.

The imported Library should contain matching paths, for example:

```text
shaders/
├── library/
│   ├── qUINT-master/
│   │   └── Shaders/
│   │       ├── qUINT_mxao.fx
│   │       └── qUINT_dof.fx
│   └── gshade-shaders/
│       └── Shaders/
│           ├── WatchDogs.fx
│           └── Clarity.fx
└── presets/
    └── MHGU_ReShade.ini
```

The preset can then refer to all four effects by their technique name and effect-file path:

```ini
; MHGU ReShade - brighter tonemapping test preset (step 3, strong) + MXAO Build 2 test
; Active: MXAO, ADOF, WatchDogs Tonemapping, Clarity.

Techniques=MXAO@qUINT-master/Shaders/qUINT_mxao.fx,ADOF@qUINT-master/Shaders/qUINT_dof.fx,WatchDogsTonemapping@gshade-shaders/Shaders/WatchDogs.fx,Clarity@gshade-shaders/Shaders/Clarity.fx
TechniqueSorting=MXAO@qUINT-master/Shaders/qUINT_mxao.fx,ADOF@qUINT-master/Shaders/qUINT_dof.fx,WatchDogsTonemapping@gshade-shaders/Shaders/WatchDogs.fx,Clarity@gshade-shaders/Shaders/Clarity.fx

[qUINT_mxao.fx]
MXAO_SSAO_AMOUNT=2.000000
MXAO_FADE_DEPTH_END=0.800000
; MXAO_DEBUG_VIEW_ENABLE=1

[qUINT_dof.fx]
bADOF_AutofocusEnable=1
fADOF_AutofocusCenter=0.500000,0.500000
fADOF_AutofocusRadius=0.600000
fADOF_AutofocusSpeed=0.300000
fADOF_ManualfocusDepth=0.001000
fADOF_NearBlurCurve=6.000000
fADOF_FarBlurCurve=1.500000
fADOF_HyperFocus=0.100000
fADOF_RenderResolutionMult=0.500000
fADOF_ShapeRadius=20.500000
fADOF_SmootheningAmount=4.000000
fADOF_BokehIntensity=0.300000
iADOF_BokehMode=2
iADOF_ShapeVertices=6
iADOF_ShapeQuality=5
fADOF_ShapeCurvatureAmount=1.000000
fADOF_ShapeRotation=0.000000
fADOF_ShapeAnamorphRatio=1.000000
fADOF_ShapeVignetteCurve=0.750000
fADOF_ShapeVignetteAmount=1.000000
fADOF_ShapeChromaAmount=-0.100000
iADOF_ShapeChromaMode=2

[WatchDogs.fx]
LinearWhite=1.150000
LinearColor=0.950000

[Clarity.fx]
ClarityRadius=3
ClarityOffset=2.000000
ClarityBlendMode=0
ClarityBlendIfDark=50
ClarityBlendIfLight=205
ClarityViewBlendIfMask=0
ClarityStrength=0.150000
ClarityDarkIntensity=0.150000
ClarityLightIntensity=0.000000
ClarityViewMask=0

[TECHNIQUES]
MXAO@qUINT-master/Shaders/qUINT_mxao.fx=true
ADOF@qUINT-master/Shaders/qUINT_dof.fx=true
```

#### What the important preset lines do

- **`Techniques=`** lists the effects enabled by the preset. Each item has the format `TechniqueName@folder/path/effect.fx`. The name before `@` must match a technique declared inside that `.fx` file; the path after `@` must match the imported Library folder structure.
- **`TechniqueSorting=`** sets the technique order. In this example, MXAO is first and ADOF is second, so ambient occlusion is applied before depth of field. Keep the same entries and order in both lines when building a simple preset.
- **`[qUINT_mxao.fx]`, `[qUINT_dof.fx]`, `[WatchDogs.fx]` and `[Clarity.fx]`** are per-effect parameter sections. The section name is the actual FX filename, including `.fx`. Put each effect's settings in its own section and use the exact parameter names declared by that shader.
- **`[TECHNIQUES]`** stores an individual on/off value for a technique: `true` means enabled and `false` means disabled. The key must match the full technique identifier, including the `@` path.

In your example, the main `Techniques=` line already lists all four effects as active. The `[TECHNIQUES]` section only has explicit `true` entries for MXAO and ADOF; **that does not turn WatchDogs or Clarity off**. Since they are already enabled in the main list and there is no `false` entry for them, they remain enabled. You can add explicit `true` entries for WatchDogs and Clarity if you prefer every state to be written out, but it is not required.

The app can also write or update entries in `[TECHNIQUES]` when you change a technique's toggle. For example, setting MXAO to `false` writes:

```ini
[TECHNIQUES]
MXAO@qUINT-master/Shaders/qUINT_mxao.fx=false
```

That explicit `false` disables MXAO even though its identifier is still present in the main `Techniques=` list. To turn it on again, change it to `true`.

#### Import and test the multi-effect preset

1. Import both complete shader-pack ZIPs into **Shader → ReShade → Library**. Keep the package names and internal folders consistent with the paths after `@`.
2. Import this INI into **Shader → ReShade → Presets**.
3. Select the preset and check that all four techniques are reported as available.
4. Select **ReShade** in the renderer selector.
5. For troubleshooting, disable all effects and enable them one at a time.

Technique status is a quick diagnostic, not a guarantee that the effect rendered:

| Status | Meaning |
| --- | --- |
| `AVAILABLE` | The effect source and its required dependencies were found. A Vulkan effect can still fail later during compilation or execution. |
| `MISSING` | The app could not find the effect, an include file or a required texture. Check the ZIP folder structure and paths in the INI and FX source. |
| `UNSUPPORTED` | The current Android ReShade renderer cannot accept that effect source or one of its features. |

When an effect is `MISSING`, compare the path after `@` with the actual folder under `shaders/library/`. For a missing texture, compare the FX file's `Source` value with the imported image path. Add `TextureSearchPaths` only if the normal package search does not locate it.

The Android renderer implements a subset of desktop ReShade's Vulkan features. Some effects may be unsupported even when their files are installed, and several effects with blur or ambient-occlusion passes can be demanding on a phone.

To try to keep the game HUD outside the ReShade-processed scene, enable **Graphics & Audio → ReShade does not affect the HUD**. This option is off by default and uses a draw-order heuristic, not a pixel mask or a guarantee for every frame. Turn off FSR and the PS1 colour filter; HDR10 and frame generation must also be disabled while validating the native ReShade path. If pre-HUD setup fails, the renderer can fall back to ordinary present-time execution, where the image may already contain the HUD. Read the [HUD protection section of the ReShade guide](docs/USER_RESHADE_GUIDE.md#hud-protection) for the exact behaviour and diagnostic log records.


### How ReShade loads textures

A texture is normally declared by the **.fx effect file**, not by the preset. Look inside the effect source for a `Source = "…"` entry. That value identifies the image the effect needs.

For example, `Shaders/ColorGrade.fx` may contain:

```hlsl
texture ColorLUT
{
    Width = 32;
    Height = 32;
    Format = RGBA8;
    Source = "Textures/ColorLUT.png";
};
```

The texture should normally stay in the same imported package as the effect:

```text
shaders/
└── library/
    └── MyPack/
        ├── Shaders/
        │   └── ColorGrade.fx
        └── Textures/
            └── ColorLUT.png
```

**You do not need to add `TextureSearchPaths` to every preset.** The app searches the effect's directory, the shader package root, and conventional package-local `Shaders`, `Textures` and `Include` directories. It can also use a basename fallback when exactly one matching file exists in that package. It does not silently choose between duplicate filenames.

Use `TextureSearchPaths` only when the effect's texture is stored in an additional or non-standard location that the normal package search does not find. For example:

```ini
TextureSearchPaths=library/MyPack/Textures
```

This is an optional extra search location, not a required line. Keep the texture filename and `Source` value in the `.fx` file consistent. Avoid PC absolute paths and paths containing `..`.

For the complete runtime limitations, depth behaviour, MXAO notes and Detailed Log troubleshooting, see the [ReShade user guide](docs/USER_RESHADE_GUIDE.md).

### Mods, cheats and additional content

#### Mods

Import supported mod folders or ZIP archives containing RomFS/ExeFS content or native-NX files. Mods can be enabled, disabled and reordered. When multiple mods replace the same virtual file, load order determines which copy wins; the Mods page can report file conflicts.

Forge plugins are loaded from `nativeNX/plugins/*.nro` found in the base game RomFS or enabled mod layers. Plugin loading and plugin API support are described in [Forge 2.0.0 plugins](#forge-200-plugins).

#### Cheats

Import Atmosphère-style `.txt` cheat files and enable supported codes from the Cheats page. Cheat files must target MHGU 1.4.0 and build ID `FB08F1D20FD1204F`; files for a different build may be ignored or behave incorrectly.

#### DLC and event content

The app provides a path to import additional content already present in a save or backup belonging to the player. This repository does not supply DLC, event quests or other game data. Some raw content-import paths remain restricted or experimental and are not part of the normal mod-install flow.

Only install mods, cheats and plugins from sources you trust. Executable plugins and patches can affect stability or alter game state, including during multiplayer sessions.

### Forge 2.0.0 plugins

The runtime contains a **baseline Forge 2.0.0 integration**, not full compatibility with every Forge plugin or API. Implemented areas include plugin loading/execution, selected NVN lifecycle callbacks, swap-chain texture access/registration, Vulkan ImGui texture access, additional ImDrawList wrappers and the filesystem functions below:

- `forge_fs_fileExists`
- `forge_fs_openFile`
- `forge_fs_getFileSize`
- `forge_fs_readFile`
- `forge_fs_closeFile`

Forge filesystem calls use the game's SDK and mounted filesystems. Detailed Log can profile filesystem operations per plugin. The runtime also registers a compatibility alias for `forge_mem_getMainRoDataAddr`; this resolves that API spelling only and does not guarantee that a whole plugin is compatible.

The current guest memory layout is:

| Region | Guest address range (end exclusive) | Capacity | Purpose |
| --- | --- | ---: | --- |
| Primary plugin region | `0x03200000–0x03E00000` | 12 MiB | Plugin NRO images and BSS; tried first |
| Hook trampolines | `0x03E00000–0x03F00000` | 1 MiB | Original-function trampoline code |
| Forge stubs | `0x03F00000–0x04000000` | 1 MiB | Forge-generated ARM stubs |
| HLE heap | `0x04000000–0x08000000` | 64 MiB | Guest-visible allocations made by host-implemented HLE functions |
| Extended plugin region | `0xF0100000–0xF8100000` | 128 MiB | Fallback for plugin images/BSS that do not fit in the primary region |

The extended plugin region is above the guest stack range. A plugin is first tried in the 12 MiB primary region and uses the 128 MiB extended region only if it does not fit. These are guest address-space ranges; they are not all committed to physical memory at startup. The game's own heap begins separately at `HEAP_BASE = 0x08000000`.

Native plugins execute code in the app's process and can affect stability. Use only plugins you trust, and treat successful loading as different from full API compatibility.

### Multiplayer and lag compensation

The app supports native Local Play over a local network and community-operated internet hubs. It also has separate crossplay modes for compatible emulator multiplayer networks, including room-based play and Ryujinx-compatible networking. All participants need compatible MHGU 1.4.0 game data and matching multiplayer protocol expectations.

The default internet hub is community-operated, not maintained by this repository. A hub server can see the connecting player's IP address. Read the online notice and connect only to servers you trust.

#### Lag compensation

Lag compensation can be enabled under **Settings → Multiplayer → Hub → Lag compensation**. It is for the app's **native Local Play network** (LAN and the app's internet hubs): it shares eligible locally confirmed melee, bow and bowgun hit reports with the player who owns the large monster, then validates reports against that player's hunt state before applying them.

It is **not used for crossplay**. It does not synchronize every damage source: kinsects, phials, gunlance shells, thrown items, cannons and Palico attacks remain on the original game path. For consistent results, participants in a native Local Play group should use builds with the same lag-compensation protocol.

**Small-monster synchronization is off by default** while its behaviour is investigated; in some circumstances small monsters may fail to attack players when synchronization is enabled.

### Saves, verification and game-code builders

- **Game folder:** choose the directory containing your own game files.
- **Verify game files:** checks the selected installation and reports missing, truncated, modified or mismatched files. It does not download or replace game content.
- **Save import/export:** import a save through the file picker and export a copy to a chosen folder. The app keeps a backup of the current save before replacing it.
- **Save folder:** choose a location for game saves and your backup workflow.
- **Android builder:** builds the game-code library on the device using a foreground service and shows progress while it runs.
- **Windows PC builder:** builds the PC game-code library separately from `MHGU.exe`. The resulting `mhgugame.dll` is specific to the selected game version and runtime interface.
- **App version and updates:** inspect the installed version and check for a newer Android release from the System page.

The builder toolchains are downloaded when first needed; they are not copies of the game. Keep separate backups of saves and game files before importing or replacing anything.

## Detailed Log and reporting problems

The standard `log.txt` is always available. **Detailed Log is off by default** and adds event-driven diagnostics and sampled subsystem summaries; it does not replace or disable the standard log.

Depending on the active subsystems, Detailed Log can report:

- Vulkan device features, present/draw/dispatch timing and texture upload/hash work.
- BC1–BC5 GPU compute-decoder use, BC CPU fallback reasons, BC6H/BC7 and ASTC CPU decoding, GPU timestamps when supported and decoded-data cache statistics.
- Asset-level open/read profiling for the busiest main-RomFS files, including the base/mod provider label.
- NVN texture/sampler slot allocations, releases, lock contention and registration state.
- Android write-watch backend selection and fallback diagnostics.
- JIT and dispatch cache statistics, interpreter fallbacks and frame hitches.
- Forge plugin execution and filesystem profiling.
- Multiplayer lag-compensation reports queued/applied/discarded and validation/authority decisions.
- Audio output timing, input/HID aggregation, import activity and save-journal recovery.

Most sampled subsystem summaries run periodically; event and error records are written when relevant. Some records appear only when the corresponding subsystem is active. A diagnostic showing that an operation was requested does not necessarily mean the GPU executed it successfully—check the result/status and fallback reason.

The decoded-texture cache is an LRU of **CPU-decoded BCn/ASTC pixel data**, not a shared Vulkan-image cache. Its default host-memory budget is 64 MiB, with a 16 MiB per-entry limit. `MHGU_TEX_DECODE_CACHE_MB=0` disables it; values from 1 to 256 set the budget in MiB. It helps only when identical compressed content is decoded again through the CPU fallback. It does not cache BC1–BC5 compute-decoder output or avoid the normal GPU upload.

Detailed Log is intended for diagnosis, not as a performance guarantee. It does not force a GPU format or enable experimental features. Logs avoid raw lag-compensation payloads, credentials and private IP values; some failed file-open records may include a sanitized game-visible virtual path, mode and error code, but not the host-private app path.

### Share a useful bug report

1. Enable **Detailed Log** before reproducing the problem.
2. Restart or reload the scene if the issue happens during startup or asset loading.
3. Reproduce the issue once and note the scene, graphics settings and approximate time.
4. Open **System → Share log** and attach the complete log.
5. Include the device/CPU/GPU, Android version or Windows version, GPU driver version, game version, selected renderer/preset and the exact steps that trigger the problem.
6. Attach a screenshot or short video when the issue is visual.

Keep logs from different devices, builds and presets separate. Do not upload game files, private save data or other copyrighted game content with a bug report.

## Builds and downloads

### Android APK

- **Published APKs:** use the repository's [Releases](../../releases) page when an Android release has been published.
- **Build Android debug APK:** [manual GitHub Actions workflow](../../actions/workflows/build-android-debug.yml). Choose a branch and run the workflow from the Actions page. It builds `arm64-v8a` on a Windows runner, verifies the native libraries and Phone Builder bundle, then uploads `mhgu-android-arm64-debug` as an artifact.
- The debug artifact is retained for **7 days**. The workflow requires the repository's Android signing secrets: `ANDROID_KEYSTORE_BASE64`, `ANDROID_KEYSTORE_PASSWORD`, `ANDROID_KEY_ALIAS` and `ANDROID_KEY_PASSWORD`.
- **Release Android APK:** the separate [Release Android APK workflow](../../actions/workflows/release-android.yml) is also manual. The release tag must match `v<VERSION>`; the workflow builds a signed APK and publishes it to GitHub Releases. It requires the same signing secrets.

### Windows PC package

The [Build Windows PC workflow](../../actions/workflows/build-windows-pc.yml) is **manual-only**. Choose a branch and select `Release` or `RelWithDebInfo`, then run the workflow. It builds the Windows x64 runtime and packages the PC distribution ZIP with a SHA-256 sidecar.

The Windows workflow uploads an Actions artifact retained for **7 days**. It does **not** create a Git tag or a GitHub Release. The package contains the runtime and builder tools, not the player's game-code library; each player builds `mhgugame.dll` from their own legally obtained files.

### Source build and versions

The platform scripts and pinned dependency steps are in:

- [Android native build script](native/build_native.sh)
- [Windows PC build script](native/build_windows.sh)
- [Dependency source fetcher](deps/fetch_sources.sh)
- [Dependency builder](deps/build_deps.sh)
- [FFmpeg builder](deps/build_ffmpeg.sh)

The root `VERSION` file is the source of the displayed app version and Android `versionName`. `VERSION_CODE` supplies the Android package version code and must increase for a published Android update. Current values are **1.0.1.5** and **20**.

A successful CI build does not replace on-device testing with the intended GPU driver and the player's own game files.

## Known limitations

- The runtime targets **MHGU 1.4.0**. Game data, cheats, mods and game-code libraries must match that version/runtime interface.
- Android requires arm64-v8a and a Vulkan 1.2-capable driver. Optional format and feature support varies by GPU/driver.
- FSR 4 is conditional on the Windows AMD driver or an external supported loader and may fall back to FSR 3.1. XeSS-SR is Windows-only and requires its runtime/GPU prerequisites.
- Custom GLSL is a single-pass Vulkan GLSL 450 path. Its colour input includes the game HUD; it has no separate HUD mask. Scene depth is optional and must be validated per scene.
- The ReShade implementation is a subset of desktop ReShade. Some FX features and add-ons are unsupported; `AVAILABLE` is not a guarantee of successful Vulkan execution.
- ReShade HUD protection is heuristic and may fall back to present-time processing. Depth-dependent effects need a valid scene-depth attachment.
- Forge 2.0.0 support covers a selected API baseline; it is not full compatibility with every plugin or add-on.
- Lag compensation is limited to eligible large-monster hit reports in native Local Play. It does not cover all damage sources or crossplay.
- Small-monster synchronization is disabled by default while its attack behaviour is investigated.
- Additional-content import paths may be restricted or experimental.
- Windows PC build artifacts are provided through Actions; they are not currently published as a Windows GitHub Release by the workflow.

## Credits and licenses

- **[Rokk (Morerokk) — MHGU Recomp](https://github.com/morerokk/MHGURecomp):** original recompiler/runtime/tooling foundation on which this project ultimately builds. The upstream portions identified in [THIRD_PARTY_NOTICES](THIRD_PARTY_NOTICES) retain their upstream licenses, including MIT where specified.
- **[KHORNE — gu-native](https://github.com/khorne-hub/gu-native):** the immediate upstream Android-oriented project from which this repository was forked. The project license and distribution conditions are included in [LICENSE](LICENSE).
- **Third-party components:** see [THIRD_PARTY_NOTICES](THIRD_PARTY_NOTICES) and the in-app **Credits & Licenses** page for the libraries, authors and license notices.

**Important license note:** the repository's [LICENSE](LICENSE) says that downloading and using the published APK on your own devices, reading the source, building for personal use, reporting issues and preparing GitHub forks/PRs are permitted without asking. It also says that redistributing the app or source, publishing builds or works based on it, and commercial use require the author's prior written permission. Third-party components remain under their own listed licenses. Read the actual license before distributing an APK, a source archive or a modified build; the upstream MIT license for identified MHGURecomp portions does not automatically relicense the whole Android/PC application or any Monster Hunter game content.

## Legal

You must supply your own copy of Monster Hunter Generations Ultimate and all game files required by the runtime. This repository does not distribute game code, ROMs, encryption keys, DLC, event quests or copyrighted game assets. Monster Hunter, Capcom and Nintendo are trademarks of their respective owners. This project is not affiliated with or endorsed by Capcom or Nintendo.