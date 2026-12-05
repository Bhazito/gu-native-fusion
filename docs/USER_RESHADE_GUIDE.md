# ReShade user guide — MHGU Recompiled / Vulkan

This guide explains how to install ReShade shader packs, import and build INI presets, understand effect and texture paths, and troubleshoot the native Vulkan ReShade renderer in MHGU Recompiled.

For the main application overview, platform requirements and current feature summary, see the [project README](../README.md).

> **Important:** this app does not run the Windows ReShade injector. It has its own ReShade FX parser, preset loader and Vulkan renderer. A preset or shader that works in desktop ReShade/GShade is not automatically compatible with this app. Desktop add-on DLLs, injector hooks and unrelated runtime files are not installed by the shader importer.

## 1. Understand the three ReShade file types

ReShade setup uses three different kinds of files. They are related, but they are not interchangeable.

| File | What it contains | Where to import it |
| --- | --- | --- |
| Shader-pack **.zip** | Effect source files, include files, textures and sometimes one preset | **Shader → ReShade → Library** |
| Effect **.fx** | The source code for one or more ReShade techniques | Import directly for a single effect, or include it in a shader-pack ZIP |
| Preset **.ini** | The enabled technique list, technique order, effect parameters and optional search paths/macros | **Shader → ReShade → Presets** |

A preset is not the shader itself. It refers to FX files by name/path and may refer to images or include files used by those FX files. Importing only an INI does not install the shader sources or textures it needs.

**Recommended workflow:** import the complete shader-pack ZIP first, import the preset INI second, inspect the technique statuses, then select ReShade as the active renderer.

## 2. Select ReShade in the app

Open **Settings → Shader → ReShade**.

The ReShade manager has two main areas:

- **Library** lists installed FX effects, include files and texture assets. It can show package/effect names and the techniques declared by each FX source.
- **Presets** lists imported INI files and their techniques. It is where you select a preset and change individual technique toggles.

The Shader page also has a separate renderer selection. The visible manager tab does not itself prove that ReShade is rendering. The active renderer can be:

- **Built-in** — the app's standard presentation path.
- **GLSL** — the custom single-pass Vulkan GLSL renderer.
- **ReShade** — the native ReShade FX/Vulkan renderer.

Selecting a ReShade effect or preset activates ReShade and switches away from GLSL. Selecting a GLSL shader activates GLSL and switches away from ReShade. Selecting the built-in renderer disables both custom renderers without deleting their installed files or saved selections.

The ReShade manager supports two usage modes:

1. **Preset mode:** use an INI to enable multiple techniques, set their order, assign parameters and provide search paths/macros.
2. **Single-effect mode:** import and select one standalone FX file. This is useful for testing an individual self-contained effect. If it needs shared includes or textures, importing the complete pack is preferable.

## 3. Import a complete shader-pack ZIP

### 3.1 Import steps

1. Open **Settings → Shader → ReShade → Library**.
2. Choose the ZIP import action.
3. Select the shader-pack ZIP in the Android file picker.
4. Wait for extraction, validation and installation to finish.
5. Search Library for the expected FX file and check its detected technique names and dependencies.
6. Import the intended preset INI through **Presets** if it was not automatically selected from the ZIP.

Import the **complete ZIP** whenever an FX file depends on .fxh includes, helper headers or external images. Importing only a single .fx file can leave its dependencies missing.

### 3.2 How the imported folder name is created

The app creates a package directory from the selected ZIP filename, without the .zip extension.

For example, importing `MyPack.zip` creates:

```text
shaders/
└── library/
    └── MyPack/
```

The files and subfolders inside the ZIP are then kept relative to that package directory.

Suppose `MyPack.zip` contains:

```text
MyPack.zip
├── Shaders/
│   ├── ColorGrade.fx
│   └── Common.fxh
└── Textures/
    ├── ColorLUT.png
    └── BlueNoise.dds
```

After import, the resulting layout is:

```text
shaders/
├── library/
│   └── MyPack/
│       ├── Shaders/
│       │   ├── ColorGrade.fx
│       │   └── Common.fxh
│       └── Textures/
│           ├── ColorLUT.png
│           └── BlueNoise.dds
└── presets/
```

The ZIP's internal folders are **not flattened**. If the archive already contains a top-level `MyPack/` folder, it stays there. The result would then be:

```text
shaders/library/MyPack/MyPack/Shaders/ColorGrade.fx
```

That extra folder is valid, but the preset path must match the folders that were actually imported. Do not assume that every ZIP starts directly with `Shaders/` or `Textures/`.

### 3.3 Nested ZIP files

Nested ZIP files are expanded into a subfolder named after the nested ZIP file, with its .zip extension removed. Their contents are not merged into the parent package root.

For example:

```text
MasterPack.zip
├── qUINT.zip
│   └── Shaders/
│       └── qUINT_dof.fx
└── GShade.zip
    └── Shaders/
        └── Clarity.fx
```

becomes a package layout similar to:

```text
shaders/library/MasterPack/
├── qUINT/
│   └── Shaders/qUINT_dof.fx
└── GShade/
    └── Shaders/Clarity.fx
```

Use the resulting folder names in the preset's paths. Nested ZIP extraction is supported up to the importer depth limit described below.

### 3.4 Supported files inside a pack

The importer retains the following shader and asset types:

| Type | Supported extensions / names |
| --- | --- |
| ReShade effects | .fx |
| ReShade effect includes | .fxh |
| Shared source/header includes | .h, .hpp, .inc, .hlsl, .glslinc |
| Texture/image assets | .png, .dds, .jpg, .jpeg, .bmp, .tga, .hdr, .tif, .tiff |
| Presets | .ini |
| Documentation/metadata | .md, .txt, .yml, .yaml, README, LICENSE/LICENCE, COPYING and NOTICE files |

The importer does not install executables, shared libraries, desktop add-on DLLs, fonts, audio files or unrelated binary files. A ZIP can therefore contain other material, but unsupported files are not installed as shader assets.

### 3.5 ZIP safety limits

The importer validates archive paths and extracted files before installing the package.

| Import limit | Maximum |
| --- | ---: |
| Expanded ZIP entries, including nested archives | 8,192 |
| One expanded entry | 32 MiB |
| Total expanded input | 512 MiB |
| Nested ZIP depth | 3 |
| ReShade FX source file at runtime | 8 MiB |
| Standalone ReShade preset INI | 4 MiB |

The total expanded-input accounting includes nested ZIP data and entries that are inspected but not retained. The importer rejects unsafe absolute paths, path traversal, case-insensitive duplicate paths, invalid/overlong paths, empty retained assets, unreadable extracted files and archives that exceed the limits.

Installation uses a temporary staging directory. The app reads the extracted files back and compares the result with the extraction manifest before installing the package. When replacing a package with the same ZIP-derived name, the previous package is preserved until the new package passes validation; restoration is attempted if the replacement fails.

**An “installed and verified” message means the ZIP passed import/read-back validation.** It does not mean that every FX compiles, that all features are implemented by Vulkan, or that the visual result is correct.

### 3.6 Automatic preset import from a ZIP

If the ZIP contains **exactly one eligible ReShade preset INI at the archive root**, the app also copies that INI into `shaders/presets/` and selects it.

The root-level INI must contain a root `Techniques=` entry. A desktop runtime configuration such as `GShade.ini` is not automatically treated as a preset. If the INI is inside a subfolder, or the archive has more than one eligible root-level preset, the app does not guess which one you intended. Import the desired INI separately through **Presets**.

## 4. Import and select a preset INI

1. Open **Settings → Shader → ReShade → Presets**.
2. Choose the INI import action.
3. Select the preset file.
4. The app copies it to `shaders/presets/` and selects it.
5. Inspect the technique list and statuses before testing the full preset.

The installed shader sources remain in `shaders/library/`. The preset remains in `shaders/presets/`. Keep the pack and preset separate; do not move the INI into the FX folder just to make a path resolve.

A standalone INI is limited to 4 MiB. Importing an INI does not automatically import its referenced shader packs. The app reads the INI and tries to locate each referenced FX file in the installed library/search roots.

## 5. Build and understand a multi-effect preset

One preset can activate multiple effects from multiple shader packs. The repo's example [MHGU_ReShade.ini](../examples/MHGU_ReShade.ini) is used here because it demonstrates four effects across two packages.

### 5.1 Packages required by MHGU_ReShade.ini

The example references:

- **qUINT:** MXAO and ADOF.
- **GShade:** WatchDogs Tonemapping and Clarity.

The library needs matching FX files:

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

The ZIP names must produce the package directory names shown above, and the internal folders must match. If the real package has another parent folder, add that folder to the reference after `@` or correct the package layout before importing.

The third-party qUINT and GShade shader packs are not bundled with the app. Import them from sources you trust and preserve their upstream license/credit files.

### 5.2 Main technique declarations

The example starts with:

```ini
Techniques=MXAO@qUINT-master/Shaders/qUINT_mxao.fx,ADOF@qUINT-master/Shaders/qUINT_dof.fx,WatchDogsTonemapping@gshade-shaders/Shaders/WatchDogs.fx,Clarity@gshade-shaders/Shaders/Clarity.fx
TechniqueSorting=MXAO@qUINT-master/Shaders/qUINT_mxao.fx,ADOF@qUINT-master/Shaders/qUINT_dof.fx,WatchDogsTonemapping@gshade-shaders/Shaders/WatchDogs.fx,Clarity@gshade-shaders/Shaders/Clarity.fx
```

Each item has this structure:

```text
TechniqueName@PackageName/path/to/effect.fx
```

- The text before `@` is the technique name declared inside the FX source.
- The text after `@` identifies the FX file inside the installed package/library.
- The package name comes from the ZIP filename (without .zip).
- The path is relative to the app's shader root by package-relative suffix; the example uses `qUINT-master/Shaders/...` and `gshade-shaders/Shaders/...`.
- Use forward slashes `/` in INI paths. The resolver normalizes path separators, but forward slashes are easiest to read and compare.

A technique name must match the name declared by the FX file. The FX filename alone is not necessarily the technique name. One .fx file can declare more than one technique, and a technique can be referenced separately from its filename.

### 5.3 `Techniques=` versus `TechniqueSorting=`

These two entries have different jobs:

| Entry | Meaning |
| --- | --- |
| `Techniques=` | Legacy root-level comma-separated list of techniques enabled by the preset |
| `TechniqueSorting=` | The ordered/selectable technique list used by the preset UI/runtime |

The app uses `TechniqueSorting=` to establish the technique list/order when it is present. It may contain optional effects that are not enabled. A technique appearing only in `TechniqueSorting=` does **not** become active by itself.

For a simple preset, it is easiest to put the same techniques in both entries and use the same order. Then the list and the intended processing order are easy to understand. In the example, MXAO precedes ADOF, so ambient occlusion is applied before depth-of-field processing.

### 5.4 What `[TECHNIQUES]` does

The `[TECHNIQUES]` section stores an explicit on/off value for individual techniques:

```ini
[TECHNIQUES]
MXAO@qUINT-master/Shaders/qUINT_mxao.fx=true
ADOF@qUINT-master/Shaders/qUINT_dof.fx=true
```

- `true` means the named technique is enabled.
- `false` means the named technique is disabled.
- The key must match the technique identifier, including the `@` effect path when the preset uses a qualified identifier.
- When you change a technique toggle in the Presets view, the app writes or updates that technique's entry in `[TECHNIQUES]`.

In `MHGU_ReShade.ini`, the root `Techniques=` line already lists all four effects as enabled. The `[TECHNIQUES]` section contains explicit `true` entries for MXAO and ADOF only. **That does not disable WatchDogs Tonemapping or Clarity.** They remain enabled because they are present in the root active list and there is no explicit `false` entry for them.

An explicit `false` overrides the active-list state for that matching technique. For example:

```ini
[TECHNIQUES]
MXAO@qUINT-master/Shaders/qUINT_mxao.fx=false
```

This disables MXAO even if its identifier is still present in the root `Techniques=` list. To turn it on again, change the value to `true`.

If a technique appears only in `TechniqueSorting=` and has no active root-list entry or explicit `true` state, it is selectable but not enabled. If you want every state to be obvious to another user, you can write explicit `true` or `false` entries for all techniques.

### 5.5 Per-effect parameter sections

Settings for an effect are placed in a section named after the actual FX filename, including .fx.

The example uses these sections:

- `[qUINT_mxao.fx]`
- `[qUINT_dof.fx]`
- `[WatchDogs.fx]`
- `[Clarity.fx]`

For example:

```ini
[qUINT_mxao.fx]
MXAO_SSAO_AMOUNT=2.000000
MXAO_FADE_DEPTH_END=0.800000

[WatchDogs.fx]
LinearWhite=1.150000
LinearColor=0.950000

[Clarity.fx]
ClarityRadius=3
ClarityStrength=0.150000
```

The section name is the FX filename, not necessarily the technique name. Keep each effect's settings in its own section. Parameter names and value types must match the uniforms declared in that FX file. If the name is misspelled or the effect does not expose that parameter, the intended change may be ignored and the shader default may remain in use.

The full example, including ADOF settings, is in [`examples/MHGU_ReShade.ini`](../examples/MHGU_ReShade.ini). Use that file as the exact source rather than retyping the entire effect stack by hand.

### 5.6 A practical way to build your own preset

1. Start from a preset known to work with the app, or create a new text INI.
2. Import the shader packs needed by the first effect.
3. Add one technique to `Techniques=` with its exact technique name and package-relative FX path.
4. Add the same identifier to `TechniqueSorting=`.
5. Put any parameter values in a section named after the FX file.
6. Import the INI and test that one effect.
7. Add the next technique, then repeat.
8. Add `[TECHNIQUES]` entries when you want to record explicit on/off states.

Do not start by activating a very large preset. Testing one effect at a time makes it much easier to distinguish a path problem, missing dependency, unsupported shader feature and incorrect effect parameter.

## 6. Effect paths and duplicate names

Different packs often contain effects with identical filenames or technique names. A short reference such as `Clarity` or `Clarity.fx` can match more than one source.

Use the `@` path to identify the intended file:

```ini
Techniques=Clarity@gshade-shaders/Shaders/Clarity.fx
TechniqueSorting=Clarity@gshade-shaders/Shaders/Clarity.fx
```

When there are duplicate candidates, make the path more specific. The resolver compares paths relative to the shader root, accepts package-relative suffixes, normalizes path separators and resolves path components case-insensitively. A reference must remain inside its package; absolute paths and unsafe parent-directory traversal are not accepted.

If more than one equally valid effect source matches the reference, the app reports it as ambiguous and marks it **MISSING**. It does not silently choose an arbitrary shader with the same filename. A longer package-relative path is the fix.

The ZIP-derived package folder is part of the path. If the ZIP was imported as `MyPack.zip`, the package is `MyPack`. Renaming the ZIP before import changes that package name; update the INI paths if you change it.

## 7. Includes and external textures

An FX effect may depend on shared .fxh files, header files, helper functions and external images. These dependencies are part of the shader pack, not optional decoration. Keep the original directory structure whenever possible.

### 7.1 Include files

An FX source can include another file with a statement such as:

```hlsl
#include "Common.fxh"
```

The resolver checks the directory containing the effect, the package root and conventional package-local folders such as `Shaders` and `Include`. The library scanner follows source includes and records missing dependencies. Include paths are resolved inside the package; the app does not allow a dependency path to escape the package root.

If an include is missing:

1. Check whether the include exists in the original ZIP.
2. Confirm that it was retained by the importer and is in the expected subfolder.
3. Check spelling and capitalization. The resolver handles case-insensitive matching, but duplicate case-folded paths are ambiguous.
4. Keep nested ZIP boundaries intact and confirm that the include is in the same package as the effect, unless an explicit search root is configured.

### 7.2 How FX textures are declared

A texture is normally declared by the **FX source**, not by the preset. Look inside the effect for a `Source = "..."` declaration.

For example:

```hlsl
texture ColorLUT
{
    Width = 32;
    Height = 32;
    Format = RGBA8;
    Source = "Textures/ColorLUT.png";
};
```

In this example, the image file should be installed at:

```text
shaders/library/MyPack/
├── Shaders/
│   └── ColorGrade.fx
└── Textures/
    └── ColorLUT.png
```

The effect's `Source` value tells the runtime which external image the effect needs. The INI does not normally need a separate line naming every texture.

### 7.3 Default texture lookup

**Do not add `TextureSearchPaths` to every preset.** The dependency resolver already checks, in order, the effect's own directory, the package root, and conventional package-local folders:

- `Shaders`
- `Textures`
- `Include`

If the exact relative path is not found, the resolver can use a basename fallback only when there is exactly one matching file inside that package. If two files in the same package have the same basename, the app reports an unresolved/ambiguous dependency rather than choosing one.

This means a normal shader pack with a layout such as `Shaders/Effect.fx` and `Textures/LUT.png` generally does not need any `TextureSearchPaths` line.

### 7.4 When `TextureSearchPaths` is useful

Use `TextureSearchPaths` only when the texture is stored in an additional or non-standard location that the normal package lookup cannot find.

For example:

```ini
TextureSearchPaths=library/MyPack/ExtraTextures
```

This is an **additional search root**, not a required setting. The path is resolved from the preset/shader search roots; the example is relative to the app's `shaders/` directory. Use the actual folder created by your ZIP filename and keep forward slashes.

A texture path must still point to a file that exists in the imported library. Adding a search path does not create the texture, rename it or change the `Source` string in the FX file. Do not use a Windows PC absolute path, Android-private absolute paths copied from another device, or `..` path traversal.

### 7.5 When `EffectSearchPaths` is useful

`EffectSearchPaths` adds roots used to search for FX source files. It is useful if an effect is stored in an extra folder that the preset's normal library search cannot locate.

For example:

```ini
EffectSearchPaths=library/MyPack/ExtraShaders
```

It is not a replacement for the correct package-relative `@` path when two FX files share a name. Use a fully qualified technique reference for duplicate-name cases.

### 7.6 Texture troubleshooting example

If an effect declares:

```hlsl
Source = "Textures/BlueNoise.dds";
```

but Library reports a missing texture:

1. Open the original ZIP's folder tree.
2. Confirm that `BlueNoise.dds` is present and the importer retained .dds assets.
3. Check the actual installed path below `shaders/library/<package-name>/`.
4. Check whether `Source` is relative to the effect file or another package subfolder.
5. Only if the image is in a non-standard folder, add that folder using `TextureSearchPaths`.
6. Re-import or refresh the library scan, then inspect Detailed Log for the unresolved dependency.

A package can install successfully while an effect remains **MISSING**: ZIP validation checks the files that were imported, while the library scanner separately checks whether the effect's declared dependencies can be resolved.

## 8. Technique status: AVAILABLE, MISSING and UNSUPPORTED

The status shown in Presets is a source/dependency/FX-front-end check. It is not a guarantee that a Vulkan pipeline has been created or that the effect has rendered correctly.

| Status | Meaning | What to do |
| --- | --- | --- |
| **AVAILABLE** | The source file was found, dependencies were resolved and the ReShade FX front end accepted the effect. | Test it in-game and inspect runtime/pipeline errors. |
| **MISSING** | The source reference could not be resolved unambiguously, or a required include/texture is missing. | Fix the package path, include or texture dependency. |
| **UNSUPPORTED** | The FX source was found but the current FX parser/compiler could not accept it. | Isolate the effect; check unsupported syntax/features or use a compatible version. |

An **AVAILABLE** technique can still fail later during Vulkan pipeline creation, resource allocation or pass execution. A **MISSING** effect can be enabled in the INI but is skipped during runtime resolution. An **UNSUPPORTED** effect can also be skipped while other techniques in the same preset continue.

A single effect source can declare several techniques. A file can compile successfully, but an individual requested technique name may still be wrong. Check the actual technique name in the FX source or the Library's technique list.

## 9. Effect parameters and preprocessor definitions

### 9.1 Ordinary effect parameters

The app reads supported preset parameters from the effect's INI section and passes them into the FX compiler/runtime.

Example:

```ini
[SomeEffect.fx]
fExampleStrength=0.5
bExampleEnabled=1
```

The parameter name must match a uniform/variable declared by that FX source. Use the correct numeric or vector syntax for the source. Vector values are commonly comma-separated, for example:

```ini
fExampleColor=1.0,0.8,0.6
```

The app does not provide a full desktop ReShade-style live editor for arbitrary shader variables. A parameter being present in the INI does not prove the FX source exposes that name or that the value was accepted. If an effect does not change as expected, first compare the section name and parameter spelling with the source file.

### 9.2 Preprocessor definitions

Some effects use preprocessor macros rather than ordinary runtime uniforms. These macros change the source before FX compilation.

A root-level definition can apply across effects:

```ini
PreprocessorDefinitions=QUALITY_LEVEL=2,ENABLE_FEATURE=1
```

An effect-specific definition belongs in that effect's INI section:

```ini
[SomeEffect.fx]
PreprocessorDefinitions=QUALITY_LEVEL=2,ENABLE_FEATURE=1
```

Use the macro name, spelling and value expected by the FX source. Do not assume that a macro is a normal runtime slider. A macro change can alter shader compilation, pass count, resource declarations and performance.

For iMMERSE MXAO, the runtime has a specific automatic FOV definition described in [Advanced MXAO notes](#13-advanced-mxao-notes).

## 10. Android Vulkan compatibility

The app has a **partial native ReShade FX implementation**. It parses FX source, resolves effects and dependencies, compiles compatible passes to Vulkan shader code and executes them with the app's Vulkan renderer.

The runtime supports a selection of graphics features, including:

- Multi-pass graphics techniques and intermediate render targets.
- Selected multiple-render-target configurations.
- Blending and sRGB output.
- Stencil handling with app-owned stencil targets.
- A limited compute path with selected typed 1D/2D storage images, sampled images, uniform-buffer bindings, bounded dispatch and selected atomic operations.

This is not full desktop ReShade compatibility. Important unsupported or restricted cases include:

- Storage buffers.
- 3D images.
- Formatless storage images.
- Unsupported atomic operations.
- Same-pass sampled/storage aliases.
- Other FX/Vulkan features not implemented by this renderer.

Compatibility depends on the effect source, selected techniques, GPU, Vulkan driver and available memory. A shader that works on Windows desktop ReShade can still be unsupported here. The app does not install desktop injector hooks, add-on DLLs or arbitrary native shader plugins.

**HDR10 presentation and frame generation bypass the native ReShade executor.** Disable both while validating ReShade so the test actually uses the ReShade rendering path.

### 10.1 Partial effect loading

An INI may enable several FX sources. The runtime can compile effects in groups where possible. If a group fails for a non-memory reason, it can roll back that attempt and isolate effects individually. One unsupported effect therefore does not necessarily prevent every other effect from loading.

The runtime records how many techniques were enabled, loaded and skipped. Use the **Vulkan preset ready** and **runtime ready** log records to see what was retained. Do not assume every enabled INI entry ran.

At execution time, techniques run in the selected order. If a pass fails, the runtime restores the colour image that entered that technique and continues with later techniques. The final image may therefore contain only part of the requested effect stack.

If no enabled technique can be compiled/resolved, the renderer keeps the original game image. If all enabled techniques are skipped, there is no ReShade output to display.

## 11. Scene DEPTH and depth-dependent effects

Depth-dependent effects such as MXAO and ADOF need a usable scene-depth image. The runtime requests scene DEPTH when a compiled effect pass actually binds the ReShade DEPTH semantic. It does not infer depth needs from a technique's name.

Depth availability depends on the game scene, render-target sequence, depth format, sample count, resolve support and driver. Menus, loading screens, cutscenes and gameplay can expose different render targets. A depth source that works in one scene is not proof that the next scene uses the same attachment.

When ordinary ReShade execution cannot obtain a valid depth image:

- The runtime marks the depth input unavailable for that execution.
- Depth-dependent techniques are skipped.
- Colour-only techniques can continue.
- The runtime does not invent or fill a fake world-depth image to make a depth effect run.

A log that says scene DEPTH is available means that a depth image was bound. It does **not** prove the image is the correct same-frame world depth for the colour input, nor that its UV orientation, convention, mip/layer and reconstruction match the camera. An incorrect but valid-looking depth image can still cause halos, flicker, incorrect occlusion or extreme DOF.

When diagnosing a depth effect, inspect the depth status and compare the colour/depth extents, format, sample count, view mip/layer and depth-convention fields. Test in a stable gameplay scene with the camera stationary before changing effect strength.

## 12. HUD protection

The optional **Graphics & Audio → ReShade does not affect the HUD** setting enables the app's pre-HUD ReShade path. It is **off by default**. The corresponding configuration key is:

```ini
[Graphics]
ReShadeHUDProtect=true
```

The purpose is to run ReShade on the tracked scene image before the game draws its HUD, so the game can draw the original HUD over the processed scene. This is not a pixel mask, a rectangular exclusion area or a semantic UI tag. The app uses a draw-order heuristic to identify the boundary between the scene and the first HUD draw.

### 12.1 Requirements

For this option to be active:

- Enable **ReShade does not affect the HUD** in **Graphics & Audio**.
- Turn **FSR off**.
- Turn the **PS1 colour filter off**.
- Keep **HDR10 off** and **frame generation off** while testing the native ReShade path.

The first two requirements are enforced by the pre-HUD path. HDR10 and frame generation bypass the native ReShade executor, so they should also be disabled for a valid test.

### 12.2 How the pre-HUD sequence works

The renderer learns a candidate scene-colour image from a completed presentation and uses it in a later frame. It remembers relevant image identity, dimensions and formats.

During a later frame, draw-state and texture-use heuristics are used to identify the first HUD draw targeting the learned scene image. At the selected boundary, the renderer:

1. Ends the active game render pass.
2. Resolves a dirty multisampled scene-colour target when required.
3. Polls/updates the selected ReShade preset for the current input image.
4. If the active preset needs depth, attempts to pair and resolve the matching scene-depth candidate.
5. Executes the ReShade techniques on the scene image.
6. Copies the processed colour output back into the tracked scene image.
7. Makes the game continue with the scene target loaded, so subsequent game HUD draws can appear over the processed scene.

The tracked scene image **H** is learned from a prior presentation, so the mechanism is temporal: the renderer does not know the final scene-colour target from the first draw alone. It validates the learned image dimensions and formats before using it.

### 12.3 Why it can fall back

The first-HUD detection is based on draw order and texture/target heuristics. It can fail when:

- The expected scene-colour image was not learned from the previous presentation.
- The render target changes size or format.
- The final present draw does not expose a separate scene image that can be tracked.
- The first HUD draw is not identified at the expected point.
- The target image cannot be resolved or copied with supported Vulkan usage.
- A depth-dependent effect needs scene DEPTH but the colour/depth pairing or depth resolve fails.

When pre-HUD processing cannot safely run, the renderer may fall back to ordinary present-time ReShade. The image at ordinary present can already contain HUD/UI, so a fallback frame is **not a protected frame**.

### 12.4 Temporal-state safety after execution begins

There is a special case if ReShade execution has already started but a later technique, output or copy step fails. Re-running the same preset at present time could advance frame-based uniforms and persistent effect textures twice in one game frame.

To avoid that, the runtime marks that pre-HUD execution has started. If a later stage fails, present-time replay is skipped rather than running the entire effect stack a second time. That frame may therefore miss the ReShade result; this avoids double-advancing temporal state.

### 12.5 What a successful log record proves

A successful record:

```text
[reshade] pre-HUD applied
```

means the ReShade output was copied into the tracked scene-colour image before the selected HUD draw. For a depth-dependent preset, the log should also show a successful pre-HUD depth pairing and that the relevant depth technique executed.

It does not by itself prove that the selected boundary is visually correct for every HUD element. Always compare a matching screenshot with the game HUD visible.

### 12.6 HUD protection test procedure

1. Import the shader packs and preset.
2. Select the ReShade renderer.
3. Enable **ReShade does not affect the HUD**.
4. Disable FSR and the PS1 colour filter. Disable HDR10 and frame generation.
5. Enable **Detailed Log** before entering the test scene.
6. First test a **colour-only** technique, such as a colour balance or tonemapping effect.
7. Confirm that the log reports a tracked scene image and **pre-HUD applied**, not a fallback.
8. Test one **depth-dependent** technique by itself, such as ADOF or MXAO.
9. Confirm the pre-HUD depth-pair record, a usable depth input, and a depth-technique summary with at least one executed technique.
10. Re-enable the remaining effects one at a time and inspect the HUD after each change.

If DOF or MXAO still affects the HUD, do not assume that AVAILABLE means depth and HUD separation are correct. Check whether the frame used a fallback. If **pre-HUD applied** appears but the HUD is still affected, preserve the full log and screenshot; the chosen target/boundary or tracked image contents require investigation.

### 12.7 Important HUD/depth log records

| Log record | What it means |
| --- | --- |
| `[reshade] H found` | A candidate scene-colour image was learned from a previous presentation. |
| `[reshade] H not found` | The renderer could not learn a usable candidate image. |
| `[reshade] previously learned H invalidated` | A previously tracked scene image no longer matches the current target requirements. |
| `[reshade] first HUD draw` | The draw selected by the first-HUD heuristic. |
| `[reshade] pre-HUD depth paired` | A colour/depth candidate pair was identified; the record includes extents, mip/layer, samples and depth-convention information. |
| `[shader][reshade] scene DEPTH is available` | The ReShade executor received a scene-depth image. |
| `[shader][reshade][detail] depth input ready` | Detailed properties of the bound depth view. |
| `[shader][reshade][detail] depth input unavailable` | The depth image could not be supplied for that execution. |
| `[shader][reshade][detail] depth technique summary` | Counts depth-dependent techniques that executed, were skipped or failed. |
| `[reshade] pre-HUD applied` | ReShade output was copied into the tracked scene image before the selected HUD draw. |
| `[reshade] pre-HUD fallback to present` | The pre-HUD route was not used; read the reason because the fallback image may already contain HUD/UI. |
| `[reshade] pre-HUD output copy failed after execution` | Execution began but copying failed; present replay was skipped to avoid advancing temporal state twice. |

For a depth-dependent HUD-protection test, collect at least the pre-HUD depth-pair line, the depth-input status, the depth-technique summary, the pre-HUD applied or fallback line, and a screenshot from the same frame/scene.

## 13. Advanced MXAO notes

The runtime has special handling for iMMERSE MXAO when the effect filename is exactly:

```text
MartysMods_MXAO.fx
```

This support does not mean that every MXAO implementation or every version of the effect is compatible.

### 13.1 FRAMECOUNT uniforms

The FX front end recognizes uniforms annotated with:

```hlsl
source="framecount"
```

The supported scalar types are **bool**, **int**, **uint** and **float**. The runtime updates registered FRAMECOUNT values once at the ReShade presentation boundary and stages them for the uniform upload.

For boolean FRAMECOUNT, even frame values are true and odd frame values are false. Effects can use this to alternate sampling patterns across frames, including checkerboard or Half Rate modes. If the effect exposes SHADING_RATE, its source may define **0 = Full Rate** and **1 = Half Rate**; confirm the meaning in the exact FX source you imported.

For diagnosing MXAO, test Full Rate first with a stable camera and valid depth. Compare Half Rate only after the Full Rate result is understood. Temporal modes can produce visible flicker if depth, motion or frame-count state is not suitable.

### 13.2 Automatic MXAO camera FOV

For MartysMods_MXAO.fx, the runtime automatically supplies:

```hlsl
_MARTYSMODS_GLOBAL_FOV
```

when the preset has not supplied a manual definition for that macro.

The automatic value is the effective vertical FOV read from the game's camera projection. It already includes the app's configured FOV adjustment and Vert+ handling. If the projection value is invalid or unavailable, the runtime uses a **60-degree fallback**.

Do not calculate the automatic value by multiplying 60 degrees by the app's FOV factor. The runtime uses the live projection value directly.

A manual override can be declared in an effect-specific section:

```ini
[MartysMods_MXAO.fx]
PreprocessorDefinitions=_MARTYSMODS_GLOBAL_FOV=75.0
```

75.0 is only an example, not a recommended MHGU value. An effect-specific override takes precedence over a root-level definition, and either explicit override takes precedence over the automatic value. Only use a manual value when you know the exact FOV expected by that effect.

### 13.3 MXAO isolation checklist

1. Enable MartysMods_MXAO.fx as the only ReShade technique.
2. Use a package-qualified @ path to the intended file.
3. Start with the effect's Full Rate mode when available.
4. Confirm the scene-depth input is available and examine the depth-pair extent, format, mip/layer and sample count.
5. Test a static camera view with nearby geometry and visible contact-shadow cases.
6. Check that AO stays local to geometry and does not darken the whole screen.
7. Check the logged automatic FOV or the manual macro value.
8. Compare Half Rate only after the Full Rate result is stable.
9. Add ADOF and other techniques only after MXAO works by itself.

A bound depth image or a successful FX pass count does not prove that depth reconstruction, view positions or normals are correct. Do not hide a depth/projection/frame-count problem by simply lowering AO strength or radius.

## 14. Render-target memory and performance

The ReShade renderer has a **256 MiB aggregate safety budget** for ReShade-owned render-target allocations. This is a guarded target-memory estimate, not a measurement of total physical GPU memory or all memory used by the game.

When allocation pressure prevents techniques from being retained, the runtime can retry at progressively lower internal target scales:

```text
100% → 75% → 67% → 50% → 40% → 33%
```

If one or more techniques have already loaded when the budget is reached, the runtime keeps those techniques and stops further allocations for later effects in that attempt. If no technique survives, a retry can be scheduled after outstanding Vulkan work retires and deferred resources are collected. If no scale succeeds, the renderer falls back to the original game image.

Screen-relative targets are scaled together. Fixed-size lookup/LUT/noise textures are not treated as screen-sized render targets. A lower internal scale reduces target allocation but can soften an effect or alter its visual behaviour.

### 14.1 Why the first activation can stutter

The first preset load can do several expensive tasks:

- Scan the library and build its dependency manifest.
- Read and preprocess FX source files and includes.
- Compile FX code and create Vulkan pipelines.
- Allocate intermediate render targets and stencil resources.
- Decode external textures and upload them.
- Build compute pipelines for effects that use the supported compute path.

Large libraries increase scanning work. More active techniques and more passes increase shader/pipeline work. Large blur, DOF, bloom, ambient-light and AO render targets increase GPU memory use and bandwidth.

For initial testing, enable only a few techniques. Add depth-dependent effects after verifying DEPTH capture, and avoid stacking several DOF, sharpening, bloom or tonemapping effects until the base preset is stable. Do not raise or bypass the memory safety budget to force a heavy preset to load.

## 15. Detailed Log and troubleshooting

Enable **Detailed Log** before importing a pack, changing a preset or reproducing a rendering problem. Importing/changing shader assets invalidates the library scan and causes it to be rebuilt. Turning Detailed Log on after a scan has completed may show the cached manifest summary; it does not necessarily repeat the entire scan just to recreate earlier diagnostics.

### 15.1 Important library and preset records

| Log text/prefix | What to inspect |
| --- | --- |
| `library inventory` | Library root, discovered FX/include/texture counts, duplicate groups, missing dependencies, depth effects and scan duration. |
| `library effect path` | Actual FX path, detected package/archive, technique count, include/texture count and source features. |
| `preset search roots` | Resolved effect and texture search roots, plus how many paths were declared by the INI. |
| `preset source selection` | Technique name, requested @ reference, resolved file path and resolution result. |
| `preset technique status` | Whether each technique is enabled and its current status/diagnostic. |
| `preset technique skipped during resolution` | An enabled technique was skipped because its source/dependencies/status were not usable. |
| `FX parser failed` / `FX parser complete` | FX preprocessing/parser result, pass/texture/sampler/storage/uniform counts and timings. |
| `Vulkan preset ready` | Loaded/skipped techniques, pass and texture counts, target bytes and internal target scale. |
| `runtime ready mode=preset` | Enabled/loaded/skipped counts, graphics/compute passes, uniforms, target bytes, depth requirement and input/output dimensions. |
| `memory budget reached` | Which effect hit the target-memory guard and how many techniques had already loaded. |

### 15.2 Important depth and HUD records

Use the records in [HUD protection](#12-hud-protection), especially:

- `depth candidate rejected`
- `pre-HUD depth paired`
- `depth input ready` / `depth input unavailable`
- `scene DEPTH is available`
- `skipping depth-dependent technique`
- `depth technique summary`
- `pre-HUD applied` / `pre-HUD fallback to present`

Do not use only the word “depth” or “captured” as proof that the depth image belongs to the correct same-frame scene. Include the rejection/status reason and the matching colour/depth extents.

### 15.3 Common problems

**No visual change**

- Confirm ReShade is the active renderer, not only the visible manager tab.
- Confirm the selected preset is the intended INI.
- Confirm at least one technique is enabled.
- Check `Vulkan preset ready` and `runtime ready mode=preset` for loaded and skipped counts.
- Confirm that an effect pass was executed; AVAILABLE by itself is not enough.
- Disable HDR10 and frame generation while testing native ReShade.

**Technique is MISSING**

- Confirm the shader-pack ZIP was imported into Library.
- Compare the package folder generated from the ZIP filename with the path after @.
- Check the FX filename and technique name separately.
- Check all .fxh/header includes.
- Check the FX Source value and the actual image path.
- Add EffectSearchPaths or TextureSearchPaths only when the normal package search is insufficient.

**Technique is UNSUPPORTED**

- Test the effect alone.
- Confirm the exact version of the shader pack.
- Check parser/compiler diagnostics for unsupported syntax, resource types or shader features.
- Remember that desktop compatibility does not guarantee compatibility with this Vulkan renderer.

**Some effects load but others do not**

- Check enabled/loaded/skipped technique counts.
- One failed effect can be isolated while other effects continue.
- Disable the failed technique and test the rest of the stack.
- Re-enable techniques one at a time to identify the one that fails.

**A texture is missing**

- Open the FX source and find Source = "...".
- Verify the matching image is inside the same imported package.
- Compare exact folders and filename spelling.
- Do not add TextureSearchPaths if the image already resides in the standard package Textures folder and is found by the default resolver.
- If the same filename appears more than once, use an unambiguous package layout rather than relying on basename fallback.

**DOF/MXAO is skipped**

- Check whether the pass actually binds scene DEPTH.
- Inspect depth capture status, pair rejection reason, extents, formats, mip/layer and sample count.
- Confirm the effect is not skipped because DEPTH is unavailable in the current menu/cutscene/gameplay state.
- Test a repeatable gameplay scene before changing effect settings.

**The HUD still receives ReShade**

- Check whether pre-HUD applied was reported for the frame.
- If pre-HUD fallback to present appears, read the reason. That frame may process the HUD.
- For depth effects, confirm that pre-HUD depth pairing succeeded and the depth technique executed.
- If pre-HUD applied appears but the HUD is affected, preserve the full log and screenshot; the chosen target/boundary or tracked image contents require investigation.

**Memory budget reached**

- Disable high-cost effects or reduce the number of active techniques.
- Inspect target bytes and internal target scale.
- Avoid stacking multiple full-screen blur/DOF/AO/bloom passes before measuring each one separately.
- Do not interpret the 256 MiB target budget as total GPU memory.

**Stutter on first activation**

- Separate the first library scan, FX parse/compile, pipeline creation and texture decode/upload from later steady-state frames.
- Large packs and many active techniques can make first activation slower.
- Compare the same scene after the preset has initialized.

### 15.4 Share a useful report

After reproducing the issue:

1. Open **System → Share log** and export the complete log.
2. Include the selected preset filename and the ZIP-derived package names.
3. Include the exact enabled techniques and whether each is AVAILABLE, MISSING or UNSUPPORTED.
4. Include the scene (menu, loading screen, cutscene or gameplay), camera state and steps used to reproduce the issue.
5. Include device model, GPU, OS version and Vulkan driver version.
6. Attach a screenshot or short video from the same test scene.
7. For HUD/depth bugs, include the full pre-HUD/depth log lines, not only the final error line.

Keep logs from different devices, builds, presets and shader-pack versions separate. Do not attach copyrighted game data, private save files, credentials or unrelated personal data.

## 16. Third-party shader sources and credits

Shader packs and presets are user-provided. The app does not bundle third-party ReShade/GShade shader libraries. Keep the original folder structure and upstream README, LICENSE, COPYING and NOTICE files when importing or sharing a shader pack.

Follow the shader author's license and distribution terms. The fact that a shader pack can be imported by the app does not give permission to redistribute it. Do not include desktop ReShade injector DLLs or add-on DLLs in an Android shader pack.

## 17. Quick checklist

Before reporting that a preset does not work, confirm:

- [ ] Complete shader-pack ZIP imported into Library.
- [ ] Correct INI imported into Presets and selected.
- [ ] ZIP filename/package folder matches the @ paths.
- [ ] Every requested technique has the correct technique name and FX file.
- [ ] Includes and Source textures are present.
- [ ] TextureSearchPaths added only if the normal package lookup cannot find the image.
- [ ] At least one technique is enabled through Techniques= and/or [TECHNIQUES].
- [ ] Technique status and runtime loaded/skipped counts checked.
- [ ] HDR10/frame generation disabled for native ReShade testing.
- [ ] FSR and PS1 filter disabled for HUD-protection testing.
- [ ] Scene DEPTH and pre-HUD pairing checked for depth-dependent effects.
- [ ] Detailed Log and matching screenshot saved.

For the app's other shader path, see the [GLSL user guide](USER_GLSL_SHADERS.md). For application setup, build information and all other features, return to the [main README](../README.md).
