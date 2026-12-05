# MHGU Recompiled — Android

A native Android application for **Monster Hunter Generations Ultimate (MHGU)**. The game runs through a recompiled native runtime with Vulkan rendering and configurable touch/controller input. It is not a console emulator.

This repository is a fork of [KHORNE's gu-native](https://github.com/khorne-hub/gu-native), which builds on [MHGU Recomp by Rokk (Morerokk)](https://github.com/morerokk/MHGURecomp). This fork adds Android application integration, touch controls, graphics options, custom shaders, mod and cheat management, multiplayer integrations and diagnostic tools.

> **Required game version:** MHGU **1.4.0**. Cheat files must match build ID `FB08F1D20FD1204F`.
>
> **Bring your own game files.** No ROM, game executable, game assets, encryption keys or copyrighted game content is included.

## Contents

- [Device requirements](#device-requirements)
- [First launch and game files](#first-launch-and-game-files)
- [Current application menu](#current-application-menu)
- [Touch controls and controllers](#touch-controls-and-controllers)
- [Graphics, audio and performance](#graphics-audio-and-performance)
- [Custom GLSL and ReShade shaders](#custom-glsl-and-reshade-shaders)
  - [ReShade: import shader packs and presets](#reshade-import-shader-packs-and-presets)
  - [How ReShade loads textures](#how-reshade-loads-textures)
  - [Multiple shaders in one preset](#multiple-shaders-in-one-preset)
- [Mods, cheats and extra content](#mods-cheats-and-extra-content)
- [Forge 2.0.0 plugin support](#forge-200-plugin-support)
- [Multiplayer and lag compensation](#multiplayer-and-lag-compensation)
- [Saves, verification and the on-device builder](#saves-verification-and-the-on-device-builder)
- [Detailed Log and diagnostics](#detailed-log-and-diagnostics)
- [Build and download](#build-and-download)
- [Known limitations](#known-limitations)
- [Credits & licenses](#credits--licenses)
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
- **ReShade does not affect the HUD**: an optional mode that applies ReShade to the scene before the game draws the HUD. It is off by default; turn off FSR and the PS1 colour filter while using it. HDR10 and frame-generation presentation do not use this native ReShade path.
- Low-end presets and individual controls for effects such as shadows, grass, particles, bloom and depth of field.
- Colour adjustments, HDR-related display handling where supported, PS1-style filtering and smooth-gradient rendering.
- Audio volume, background mute and reverb settings.

The renderer uses Vulkan. It probes device capabilities and logs relevant GPU features. Unsupported optional capabilities are not assumed to exist simply because the device uses a recent Android version.

### HUD Size and Text Outline

- **HUD Size** scales the game's quest HUD from 100% down to 60%, in 5% steps. The setting changes the overall HUD scale rather than individually resizing each HUD element.
- **Text Outline** adds a dark outline around quest dialogue and help-box lettering to improve readability over bright backgrounds. It does not outline every label or every piece of text in the game.

### Texture format compatibility

Some game textures use BCn or ASTC compression. When the GPU cannot sample the required format, the renderer now attempts a Vulkan compute decoder for **BC1–BC5** and uploads the decoded result. If compute setup, device limits or buffer allocation prevent that path, the existing CPU decoder remains the fallback. **BC6H and BC7 remain CPU-decoded**; ASTC fallback is also unchanged. The expanded image still uses more memory than the compressed source, and compute decoding must be measured on the target GPU rather than assumed to improve every workload.

The runtime also includes texture upload workers, Vulkan resource tracking and NVN texture-slot protection. These systems are intended to improve robustness and make texture-related stalls or resource problems easier to diagnose. Their effect must be measured on the target device.

### Audio output timing

On Android, the audio output asks SDL for a 480-frame device buffer by default (10 ms at 48 kHz). The actual device period is queried at runtime; device behaviour can differ from the requested hint. Detailed Log records the requested hint and actual output period when available.

## Custom GLSL and ReShade shaders

The **Shader** page contains two separate renderer tabs: **GLSL** and **ReShade**. A separate renderer selector at the top switches between the built-in presentation renderer, custom GLSL and ReShade. Selecting ReShade disables GLSL as the active renderer but retains the last GLSL file selection for later use; switching back to the built-in renderer also preserves both saved shader choices.

### GLSL

The GLSL tab manages custom **single-pass Vulkan GLSL fragment shaders**. It lists installed `.glsl` files, marks the active shader, allows shader selection and removal, switches back to the built-in renderer, and exposes annotated live parameters. **Import GLSL shader (.glsl)** opens the Android document picker and copies the selected shader into the app's `shaders/` directory. The Android source-file limit is 2 MiB. Shader changes are detected and hot-reloaded by the render thread without restarting the game.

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

### Live GLSL parameters

The current runtime supports up to **16 live controls per GLSL shader**. It reads one annotation comment for each control:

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

Supported types are `float`, `int` and `bool`. Names must be GLSL-style identifiers. The label appears in the settings menu; when omitted, the parameter name is used. Float and integer values appear as adjustable number rows, while booleans appear as toggles. Values are clamped to the declared range; integer values and steps are rounded to whole numbers.

The app injects a uniform block at **set 0, binding 2** and exposes each value as `PARAM_<name>`. Use that generated macro in the shader code, for example `PARAM_saturation`; do not declare another resource at binding 2. Changes are applied through a uniform buffer without recompiling the shader. Each shader's values are saved in a sidecar file named `<shader>.params`, and **Reset shader parameters** restores the defaults from the annotations.

### MHGU World Style v5.2 — no depth of field

The World Style v5.2 shader you supplied is a **single-pass Vulkan GLSL 450 colour shader**. It has no DoF stage and does not declare or sample `depthTex`; it processes the game image through `t` and writes the result to `o`.

Its processing sequence is:

1. **Sharpen** — edge-based sharpening with a configurable clamp.
2. **Soft bloom** — a 12-tap kernel with threshold, softness, size, tint and per-pixel rotation.
3. **Split-toning and bloom blend** — shadow/highlight colour tints and a screen-style bloom blend.
4. **Colour grading** — foliage hue shift, saturation, vibrance and sky adjustment.
5. **Filmic response** — contrast curve and black lift.
6. **Vignette and dither** — edge darkening and subtle per-pixel noise.

The source groups its settings with comments such as `//@group Sharpen`, `//@group Bloom`, `//@group Warna` and `//@group Vignette & dither`. These headings make the GLSL source easier to edit; **the current runtime does not turn `//@group` into grouped menu controls**.

This shader uses a different, compile-time macro convention:

```glsl
//@group Sharpen
#ifndef SHARPEN
#define SHARPEN 0.50   //@param 0.0 2.0 0.05 Kekuatan sharpen
#endif
```

The `#ifndef` guard keeps the default value unless `SHARPEN` has already been defined. To change a value manually, either edit the default in the `#define` line or insert an override such as `#define SHARPEN 0.75` immediately after `#version 450`. The override must appear before the guarded default. A changed source must be recompiled/reloaded.

**Important compatibility note:** the short annotation shown in this shader (`//@param minimum maximum step label`) is not the live-control syntax currently parsed by the app. The runtime expects the full `// @param name type default minimum maximum step label` format shown above, and the shader must use the corresponding `PARAM_<name>` macro for the setting to respond to the menu. As supplied, the v5.2 shader's `#define` values are manual compile-time settings; its `//@group` headings and short annotations do not create sliders or grouped controls. The shader declares **17** such settings, while the current live-control limit is 16; converting all of them to live controls would also require addressing that limit.

Because this v5.2 shader does not use scene depth, it avoids depth-dependent DoF behaviour and does not need a depth sampler. It still receives the final game image through `t`, including the game's 2D HUD, so ordinary GLSL processing also affects HUD pixels. The Forge overlay is drawn afterward.

A compile or pipeline failure is logged and falls back to the built-in presentation shader. Custom GLSL replaces the built-in presentation filters in SDR. HDR output uses the native presentation path.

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

One ReShade preset can enable several effects at the same time. The following is your **MHGU brighter tonemapping + MXAO Build 2 test preset**, used here to show how a multi-effect INI is structured. It uses four effects from two shader packs:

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
    └── MHGU_Brighter_MXAO_Test.ini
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

To keep the game HUD outside the ReShade-processed scene, enable **Graphics & Audio → ReShade does not affect the HUD**. This option is off by default and requires FSR and the PS1 colour filter to be disabled.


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

**You do not need to add `TextureSearchPaths` to every preset.** The app already searches for a texture in the effect's directory, the shader package root, and the package's conventional `Shaders`, `Textures` and `Include` directories. It can also find a uniquely named file elsewhere inside that package. It will not guess if multiple files have the same matching filename.

Use `TextureSearchPaths` only when the effect's texture is stored in an additional or non-standard location that the normal package search does not find. For example:

```ini
TextureSearchPaths=library/MyPack/Textures
```

This is an optional extra search location, not a required line. Keep the texture filename and `Source` value in the `.fx` file consistent. Avoid PC absolute paths and paths containing `..`.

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

The current guest layout has a primary plugin allocation range and a separate extended range for plugins that do not fit in the primary range. The trampoline, stub and HLE regions remain separate:

| Region | Guest address range (end exclusive) | Capacity | Purpose |
| --- | --- | ---: | --- |
| Primary plugin region | `0x03200000–0x03E00000` | 12 MiB | Plugin NRO images and BSS; tried first for each plugin |
| Hook trampolines | `0x03E00000–0x03F00000` | 1 MiB | Original-function trampoline code |
| Forge stubs | `0x03F00000–0x04000000` | 1 MiB | Forge-generated ARM stubs executed by the interpreter |
| HLE heap | `0x04000000–0x08000000` | 64 MiB | Guest-visible allocations made by host-implemented HLE functions |
| Extended plugin region | `0xF0100000–0xF8100000` | 128 MiB | Fallback allocation range for plugin images and BSS that do not fit in the primary region |

The extended plugin range is separate from the 78 MiB span below the game's own heap; it is placed above the guest stack range. A plugin is first loaded into the 12 MiB primary region. Only when it does not fit does the loader try the 128 MiB extended region. Each plugin allocation includes its image and BSS, with a 64 KiB alignment allowance between modules. These capacities are address-space limits, not memory committed in full at startup.

The HLE heap ends at `0x08000000`. The game's own heap begins separately at `HEAP_BASE = 0x08000000`; it is not part of the HLE heap.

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

**Detailed Log is off by default, but the standard log is not disabled.** With it off, normal startup, device/Android information, Vulkan initialization, effective configuration, loader/module and mod/plugin load results, write-watch fallback notices, warnings, errors and crash/fatal messages remain available in `log.txt` and Android Logcat. Detailed Log adds event-driven records and sampled subsystem summaries; it does not replace the standard log.

| Subsystem | What the log records |
| --- | --- |
| **Vulkan and textures** | Vulkan interval counters, GPU wait time, draw/dispatch activity, upload/hash work, BC1–BC5 compute decoding, CPU fallback reasons, BC GPU timestamp timings when supported, CPU decode timings, decoded-cache hit/miss/eviction totals and format capability probing |
| **Asset-level profiling** | Top eight main-RomFS files by combined open/read time every 10 seconds, with virtual asset path, base-game or mod source label, read count, bytes, open time, read time and longest read |
| **NVN texture slots** | Texture/sampler allocations and frees, lock contention and wait time, live slots preserved, and texture registration state at slot release |
| **Android write-watch** | Active backend, renderer queries, changed pages and protection faults. If `userfaultfd` is unavailable, the log records the failure reason and `errno`/system error before falling back to `mprotect`; Detailed Log adds a structured diagnostic |
| **JIT** | Effective JIT state, generated blocks/instructions/bytes, 32 MiB arena size per guest thread, arena resets and interpreter fallbacks. The larger arena is intended to reduce cache resets; its memory impact still needs device testing |
| **Dispatch** | Dispatch v2 is enabled by default on this development branch. Its two-way guest-function cache, HLE cache and page-indexed lookup are profiled separately, including second-way hits, HLE lookups and function-table lookups. Set `MHGU_PERF_DISPATCH=0` to compare with the legacy path |
| **Forge plugins** | Per-plugin execution wall/CPU timing and per-plugin filesystem call counts, errors, bytes and timing |
| **High-FPS attack windows** | Hunter/monster attack-window alignment counts and adjustment categories |
| **Hitch profiler** | Long frame intervals by thread; intentional pauses while the in-game menu is held reset the profiler baseline, and the input polling thread is excluded from frame-hitch reports |
| **Loader and file-open diagnostics** | Loader summaries distinguish imports successfully bound to host functions; failed filesystem opens report the guest-visible path, open mode and preserved error code |
| **Native Local Play lag compensation** | Reports queued/applied/discarded, damage totals, queue pressure, malformed reports, trust checks and owner/peer readiness decisions |
| **Audio** | Android sample-frame hint, actual device period, output queue target and existing periodic mix/queue statistics |
| **Input and display** | HID state changes are aggregated into approximately one-second summaries instead of one line per button transition; Android input-loop summary, controller dispatch setup, accessibility setup, frame-cap and frame-generation display requests |
| **Imports and files** | Android import picker requests, save-journal commits/recovery/discards, and detailed `OpenFile` failures with the guest-visible virtual path, mode and `errno` (not the host-private app path) |

Most new subsystem summaries use approximately 10-second windows. Vulkan's existing interval report runs approximately every 2 seconds; the Android input-loop summary runs every 60 seconds; HID state-change aggregation uses an approximately one-second window and emits only when transitions occurred. Event-based records are emitted when a relevant state change or failure occurs. Some statistics only appear when the corresponding subsystem is active. Dispatch v2 statistics should be read as a breakdown: second-way cache hits can still be included in the aggregate slow-path counter, so compare the sub-counters and actual frame/CPU measurements rather than interpreting that aggregate as pure table misses.

Detailed Log does not enable every experimental feature or force a GPU format. Its image-format capability probe is probe-only and does not change the game's selected texture format. For BC texture diagnostics, DetailedLog records which mip levels use compute or CPU fallback, the reason a level falls back, compressed and decoded byte totals, CPU preparation/decode timings, and Vulkan compute timestamp averages and maxima where queue timestamps are supported. GPU timestamp results are polled after their submission completes; reading them does not force a queue-wide wait. If the device does not expose compute timestamps, CPU-side timings and path counts remain available.

The asset profiler adds a 10-second summary of the eight main-RomFS files with the highest combined open/read time. Each entry reports the game's virtual asset path, the actual provider label (base, mod folder or merged-mods), read count, bytes, accumulated open/read time and maximum individual read time. It reports file/archive assets as they are read; it does not unpack .arc containers to name textures embedded inside them.

The decoded-texture cache is an LRU of CPU-decoded BCn/ASTC pixel data, not a shared Vulkan-image cache. Its default host-memory budget is 64 MiB, with a 16 MiB per-entry limit. Set MHGU_TEX_DECODE_CACHE_MB=0 to disable it, or 1–256 to set the budget in MiB. It only helps when identical compressed content is decoded again through the CPU fallback; it does not cache BC1–BC5 compute-decoder output or avoid the normal GPU upload. Detailed Log reports cache hits, misses, bytes reused, estimated CPU decode time saved, evictions and resident memory. These diagnostics are intended for diagnosis, not as a benchmark guarantee or an optimization by themselves.

Sensitive information is intentionally limited: Detailed Log summaries do not include raw lag-compensation payloads, credentials or private IP values. Forge filesystem profiling reports operation names and aggregated timings rather than file contents; a failed guest `OpenFile` diagnostic may include the sanitized guest-visible virtual path, mode and error code, but not the host-private app path. Ordinary error messages remain available even when Detailed Log is off.

When reporting a problem, reproduce it with Detailed Log enabled and use **Share log** from the System page. Include the steps that caused the issue and the approximate time in the log.

## Build and download

### Download

Use the repository's [Releases](../../releases) page for published Android APKs. Do not assume an APK from another fork or an older commit contains the same features as this branch.

### Android debug build

The repository includes a GitHub Actions workflow named **Build Android debug APK**. It builds the `arm64-v8a` Android package on a Windows GitHub Actions runner, verifies the required native libraries and Phone Builder bundle, then uploads a debug APK artifact. The workflow is **manual-only**: open the Actions tab, choose **Build Android debug APK**, select the development branch to build, then choose **Run workflow**. Pushes to branches do not start a build automatically:

```text
mhgu-android-arm64-debug
```

The artifact is temporary and has a 7-day retention period. This debug workflow requires the repository's Android signing secrets:

- `ANDROID_KEYSTORE_BASE64`
- `ANDROID_KEYSTORE_PASSWORD`
- `ANDROID_KEY_ALIAS`
- `ANDROID_KEY_PASSWORD`

The release workflow is separate and is not triggered by this debug build; a signed public release is created only when its release workflow is explicitly run and the release tag matches `VERSION`.

### Source version

The repository-root `VERSION` file supplies the app's visible version and Android `versionName`. `VERSION_CODE` supplies the Android package version code and must increase for a published update. Current source values: **1.0.1.5** and version code **20**.

## Known limitations

- The runtime targets MHGU 1.4.0; game data and cheat compatibility are version-specific.
- Vulkan support and optional graphics features depend on the device and driver.
- Forge 2.0.0 support is a selected API baseline, not full compatibility with every plugin.
- Forge 2.0.0 support is a selected API baseline, not full compatibility with every plugin.
- Lag compensation applies only to eligible large-monster hit reports in native Local Play. It does not cover all weapon damage sources or crossplay.
- Custom GLSL is single-pass Vulkan GLSL 450, with a 2 MiB source limit and a maximum of 16 annotated parameters.
- DLC/raw extra-content import paths may be restricted or experimental.
- A successful CI build does not replace testing on the intended Android device, GPU driver and legally obtained game files.

## Credits & licenses

- **[Rokk (Morerokk) — MHGU Recomp](https://github.com/morerokk/MHGURecomp):** original recompiler, runtime and tooling foundation on which this project ultimately builds. The upstream project's own code is released under the MIT License. Its copyright and permission notice are retained in [THIRD_PARTY_NOTICES](THIRD_PARTY_NOTICES).
- **[KHORNE — gu-native](https://github.com/khorne-hub/gu-native):** the immediate upstream Android-oriented project from which this repository was forked. Its project license and distribution conditions are preserved in [LICENSE](LICENSE).
- **Third-party components:** see [THIRD_PARTY_NOTICES](THIRD_PARTY_NOTICES) for the libraries, upstream projects and their respective license notices.

**Important licensing distinction:** the MIT license for MHGU Recomp applies to the upstream portions identified by that license; it does not automatically relicense the rest of this Android fork. The repository's own [LICENSE](LICENSE) applies to the app/source portions it covers and requires the author's prior written permission for publishing builds of this project or redistributing its app/source code. Read that file before sharing APKs, source archives or modified builds. The upstream MIT license also does not cover Monster Hunter game code or data.
 
## Legal

You must supply your own copy of Monster Hunter Generations Ultimate and all game files required by the runtime. This repository does not distribute game code, ROMs, encryption keys or copyrighted game assets. Monster Hunter, Capcom and Nintendo are trademarks of their respective owners. This project is not affiliated with or endorsed by Capcom or Nintendo.
