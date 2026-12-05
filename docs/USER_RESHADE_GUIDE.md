# ReShade user guide — Android / Vulkan

This guide describes the native ReShade FX path in the Android app: installing shader packs, importing INI presets, resolving effects and dependencies, understanding runtime limits, and diagnosing depth or HUD-protection problems.

The app uses its own ReShade FX front end and Vulkan executor. It does **not** inject the Windows ReShade DLL, load desktop injector hooks, or install ReShade/GShade add-on DLLs. A preset that works on Windows is not automatically compatible with this Android implementation.

## ReShade tab and renderer selection

Open **Settings → Shader → ReShade**. The manager has two views:

- **Presets** lists imported INI files, their techniques and dependency/compile status. Technique toggles can be changed here.
- **Library** indexes installed FX effects, include files and supported texture assets. Search can match effect filenames, package folders and declared technique names.

The visible manager tab is separate from the active renderer. Selecting a GLSL shader activates GLSL and disables ReShade. Selecting a ReShade FX effect or INI preset activates ReShade and disables GLSL. **Use built-in renderer** disables both custom renderers without deleting the saved selections.

The shader-home marker files are:

| File | Purpose |
| --- | --- |
| **active_system.txt** | Active renderer: **builtin**, **glsl** or **reshade** |
| **active_reshade_kind.txt** | Whether ReShade uses a direct FX effect or an INI preset |
| **active_preset.txt** | Last selected ReShade preset |
| **reshade_active.txt** | Last selected direct FX effect |

## Import a shader library

1. Open **Settings → Shader → ReShade → Library** and choose the ZIP import action.
2. Select the shader-pack ZIP using Android's file picker.
3. Let the importer extract, validate and install the package. Do not flatten or rearrange its internal folders.
4. Search the Library for the expected FX file and confirm that its includes and textures were indexed.
5. Import the preset INI separately if the ZIP did not contain exactly one eligible root-level preset.

The installed package is placed under **shaders/library/<pack-name>/**. The package name is derived from the selected ZIP filename without the .zip extension. This matters when a preset uses a package-qualified effect path after the @ character. Keep the ZIP filename stable once the preset has been written, or update the paths in the preset to match the new installed package folder.

The importer preserves relative folders. A nested ZIP is expanded into a matching subfolder rather than merging its contents into the parent package. This helps preserve source-relative include and texture paths and reduces collisions between packs.

Supported pack assets include:

- ReShade source and include files: **.fx**, **.fxh**, **.h**, **.hpp**, **.inc**, **.hlsl** and **.glslinc**
- Texture/image files: **.png**, **.dds**, **.jpg**, **.jpeg**, **.bmp**, **.tga**, **.hdr**, **.tif** and **.tiff**
- Presets and documentation: **.ini**, **.md**, **.txt**, **.yml** and **.yaml**, plus README, license, copying and notice files

The importer does not install executables, shared libraries, desktop add-on DLLs, fonts or unrelated binary files.

### ZIP safety and validation

The current importer enforces these archive limits:

| Limit | Maximum |
| --- | ---: |
| Expanded entries | 8,192 |
| One expanded entry | 32 MiB |
| Total expanded input | 512 MiB |
| Nested ZIP depth | 3 |

Absolute paths, path traversal, case-insensitive duplicate paths, unreadable or empty retained files, and over-limit archives are rejected. The importer extracts to a staging directory, checks that installed files can be read back, and then moves the package into its library location. When replacing an existing package, it preserves the previous copy until the new package passes final validation; restoration is attempted if the replacement fails.

An FX source file must also fit the runtime's 8 MiB effect-file limit. A standalone preset INI is limited to 4 MiB.

If a ZIP contains exactly one eligible root-level ReShade preset INI, the app also copies and selects that preset automatically. The INI must contain a ReShade technique selection. Desktop runtime configuration files such as **GShade.ini** are not treated as presets. If the ZIP contains no eligible root-level preset or has multiple candidates, import the intended INI separately through **Presets**.

**Import success only confirms archive and file validation.** It does not confirm that the FX source compiles, that every feature is supported by Vulkan, or that the effect will look correct in-game.

## Import and select a preset

A ReShade INI is a configuration file, not a shader pack. It selects techniques and stores effect settings; it normally does not contain the FX source, include files or external textures those techniques require.

Recommended order:

1. Import the shader-pack ZIP into **Library**.
2. Import the intended **.ini** through **Presets**. If the pack auto-imported exactly one root-level preset, check that it is the intended one.
3. Select the preset and inspect every technique's status.
4. Resolve missing FX files, includes or textures before testing.
5. Select **ReShade** as the active renderer, enter a consistent gameplay scene and inspect the runtime log.

The preset is stored under **shaders/presets/**; effect sources remain under **shaders/library/**. The resolver reads **Techniques**, **TechniqueSorting**, **EffectSearchPaths**, **TextureSearchPaths**, **PreprocessorDefinitions** and effect-parameter sections.

### Techniques, TechniqueSorting and TECHNIQUES

The app accepts the two common technique-selection forms:

- The legacy root-level **Techniques=** entry is a comma-separated list of enabled technique identifiers.
- Entries under **[TECHNIQUES]** are per-technique boolean states, for example **name=true** or **name=false**. These saved states can override the legacy enabled list for the matching technique.
- **TechniqueSorting=** defines the selectable technique order/list. It can include optional techniques that are not enabled.

Example:

    Techniques=FXAA@MyPack/Shaders/FXAA.fx
    TechniqueSorting=FXAA@MyPack/Shaders/FXAA.fx,ADOF@MyPack/Shaders/qUINT_dof.fx

    [TECHNIQUES]
    FXAA@MyPack/Shaders/FXAA.fx=true
    ADOF@MyPack/Shaders/qUINT_dof.fx=false

Only enabled techniques are compiled for the preset. A name that appears only in TechniqueSorting does not automatically enable the effect. Start with one enabled technique, confirm it runs, and add effects gradually.

When a technique is toggled in the Presets view, the app writes or updates its true/false entry in the INI's **[TECHNIQUES]** section. It does not rewrite the FX source or delete the installed library assets.

### Resolve duplicate effect names

Different shader packs may contain different files with the same basename or technique name. A basename-only reference can therefore be ambiguous.

Qualify an effect with **@** followed by its path under the installed package:

    Techniques=Clarity@MyPack/Effects/Clarity.fx
    TechniqueSorting=Clarity@MyPack/Effects/Clarity.fx

Use forward slashes and match the installed folder and file path. The resolver normalizes path separators and rejects absolute paths or parent-directory traversal. If multiple equally suitable sources match, the technique is marked **MISSING** as ambiguous instead of silently selecting an arbitrary file.

Remember that **MyPack** in this example must match the installed package directory, which is based on the imported ZIP filename.

### Include files and external textures

An FX file may depend on shared **.fxh** include files and external images. Keep the original directory structure when packaging the source.

The dependency resolver checks the effect's directory and package-local locations, including the package root and conventional **Shaders**, **Textures** and **Include** folders. It also has a package-local basename fallback when there is exactly one matching file. Ambiguous matches are not silently chosen.

Texture assets declared by an effect are commonly referenced through its source declaration, such as **Source = "..."**. Place the image in the pack so the relative path can resolve. **TextureSearchPaths** is available for presets that need to point to a non-standard texture directory; it is normally unnecessary when the pack uses its conventional folders and relative paths. **EffectSearchPaths** can be used when a preset needs an additional effect search root.

Do not guess a path from a download page or the original archive name. Check the folder that was actually installed in Library. If a texture or include is missing, use Detailed Log to see the unresolved dependency and the attempted resolution.

### Technique status

| Status | Meaning |
| --- | --- |
| **AVAILABLE** | The requested FX source exposes the technique, required dependencies were found, and the ReShade FX front end accepted the source. This does not prove that Vulkan pipeline creation or frame execution will succeed. |
| **MISSING** | The effect source or an unambiguous source match was not found, or a required include/texture could not be resolved. |
| **UNSUPPORTED** | The discovered source could not be accepted by the current FX parser/compiler. |

Treat these statuses as source/dependency checks. Final compatibility requires the Vulkan runtime to create and execute the technique's passes. Even a successfully executed pass still needs visual validation.

### Effect parameters and preprocessor definitions

Preset parameters for an effect belong in a section named after the FX filename, including its extension:

    [SomeEffect.fx]
    fExampleStrength=0.5
    bExampleEnabled=1

Parameter names and value types must match uniforms declared by that FX source. Vector values use comma-separated components. Invalid names, malformed values and values that do not map to supported uniforms may be ignored; the effect's default can remain in use. The app applies supported preset uniform values during effect compilation. It does not provide a full desktop ReShade-style live editor for arbitrary shader variables.

Some effects use preprocessor macros instead of ordinary uniforms. The app accepts root-level and effect-specific **PreprocessorDefinitions** entries:

    [SomeEffect.fx]
    PreprocessorDefinitions=QUALITY_LEVEL=2,ENABLE_FEATURE=1

Use the exact macro names and values expected by the shader. A preprocessor definition changes compilation; it is not a runtime uniform. For an effect-specific definition, place it in the section named after that effect's FX filename.

## Android Vulkan runtime and compatibility

The ReShade renderer is a **partial Android implementation**, not full desktop ReShade compatibility. FX sources are compiled to Vulkan-compatible shader code and executed by the app's native Vulkan renderer.

The runtime supports multi-pass graphics techniques, intermediate render targets, selected multiple-render-target configurations, blending, sRGB output and stencil handling. A limited compute path supports selected typed 1D/2D storage images, sampled images, uniform-buffer bindings, bounded dispatch and selected atomics.

Important unsupported or restricted cases include storage buffers, 3D images, formatless storage images, unsupported atomic operations, same-pass sampled/storage aliases and other FX/Vulkan features not implemented by the runtime. Compatibility depends on the actual shader source, the GPU and its Vulkan driver. A shader that compiles on desktop may still be unsupported here.

**HDR10 presentation and frame generation bypass the native ReShade executor.** During testing, keep both disabled so you are testing the ReShade path rather than the stock presentation path.

### Partial technique loading and execution

Enabled techniques are compiled in groups by FX source where possible. If a group fails for a non-memory reason, the runtime can roll back that attempt and isolate techniques individually. One unsupported effect therefore does not always prevent other effects in the same preset from loading.

At execution time, techniques run in order. If a technique's pass fails, the runtime restores the colour image that entered that technique and continues with later techniques. This can leave part of the intended effect stack unapplied. Check the loaded/skipped counts and actual pass execution; do not assume that an enabled INI entry ran.

If no enabled technique can be compiled, the renderer keeps the original game image. If all enabled techniques are skipped, there is no ReShade output to display.

### Scene DEPTH and depth-dependent effects

Scene DEPTH is requested when a compiled pass actually binds a depth sampler. The runtime does not infer depth requirements from an effect's name.

Depth availability depends on the scene, render-target sequence, format, sample count and driver. Menus, loading screens, cutscenes and gameplay may not expose the same usable depth attachment. If no valid scene-depth input is available during ordinary ReShade execution, the runtime skips only the techniques that require depth and continues with colour-only techniques. It does not fabricate depth values.

A log reporting that DEPTH was captured means an image was bound for that execution. It does **not** prove that the image contains the correct same-frame world depth for the presented colour, or that its convention, UV orientation, mip/layer and reconstruction match the game camera. Validate depth-dependent effects visually using a consistent scene and camera.

## HUD protection

The **Graphics & Audio → ReShade does not affect the HUD** setting enables the app's optional pre-HUD execution path. It is **off by default**. The configuration key is **Graphics.ReShadeHUDProtect**.

The path is intended to run ReShade on the scene before the game draws its HUD. FSR and the PS1 colour filter must be off. HDR10 and frame generation must also be disabled because they bypass the ReShade executor.

### How the pre-HUD path works

The renderer learns a candidate scene-colour image from a completed presentation and reuses it on a later frame. It then uses render-state and texture-use heuristics to identify the first HUD draw for that image. At the selected boundary, it ends the active render pass, optionally captures/pairs scene DEPTH when the preset needs it, executes ReShade, and copies the processed colour back into the scene image. The game can then continue drawing the HUD over that image.

This is a draw-order heuristic, **not pixel-level HUD segmentation or a semantic UI tag**. It can fail to identify the correct boundary, and it cannot promise identical behaviour across every scene, render-target change or future game update.

### Fallback and what it means

The path can fall back to ordinary present-time ReShade execution if it cannot safely use the learned scene-colour image or, for a depth-dependent preset, cannot pair and resolve a usable depth input before execution. The ordinary present image may already contain HUD/UI, so a fallback frame is **not a protected frame**.

There is an important temporal-state exception. Once ReShade execution has started, the same frame is not replayed at present if a later technique or output copy fails. Replaying could advance frame-count uniforms or persistent effect textures twice. That frame may therefore miss the ReShade result rather than run the effect a second time.

A successful **[reshade] pre-HUD applied** record confirms that the processed output was copied into the tracked scene-colour image at the selected pre-HUD boundary. For a depth-dependent preset, also check that the pre-HUD depth pair succeeded and that the relevant depth technique executed. These records are important diagnostics, but the final screenshot still needs visual inspection.

### Validate HUD protection

1. Import the FX pack and its dependencies, then import and select the preset.
2. Select **ReShade** as the active renderer.
3. Open **Graphics & Audio** and enable **ReShade does not affect the HUD**.
4. Turn **FSR off** and turn the **PS1 colour filter off**. Keep HDR10 and frame generation disabled while testing.
5. Enable **Detailed Log** before reproducing the scene.
6. Test one colour-only technique first. Confirm the successful pre-HUD route in the log.
7. Test one depth-dependent technique by itself. Confirm a pre-HUD depth pair, a usable scene DEPTH input, an executed depth technique and the successful pre-HUD output copy.
8. Re-enable the remaining techniques gradually.

Useful HUD/depth records include:

| Log record | Meaning |
| --- | --- |
| **[reshade] H found** | The renderer learned a candidate scene-colour image from a previous presentation. |
| **[reshade] H not found** / **H invalidated** | The candidate could not be learned or is no longer valid for the current target. |
| **[reshade] first HUD draw** | The draw selected by the first-HUD heuristic. |
| **[reshade] pre-HUD depth paired** | A candidate scene-depth image was paired with the scene-colour image; the record includes extent, mip/layer, sample count and depth-convention diagnostics. |
| **[shader][reshade] scene DEPTH is available** | The ReShade executor received a depth image. |
| **[shader][reshade][detail] depth technique summary** | Counts depth-dependent techniques that executed, were skipped or failed. |
| **[reshade] pre-HUD applied** | The ReShade output was copied into the tracked scene-colour image before the selected HUD draw. |
| **[reshade] pre-HUD fallback to present** | The pre-HUD route was not used. Read the reason; the frame may process the HUD in ordinary present-time execution. |

For a depth test, check all of the following: the depth-pair record, a usable DEPTH input, at least one depth technique in the execution summary with **executed greater than zero**, and **pre-HUD applied**.

If the HUD still visibly receives DOF or another effect, do not assume that an **AVAILABLE** technique or a depth-captured status proves HUD separation. Check whether the frame used the fallback route and inspect the selected first-HUD draw and candidate image. If **pre-HUD applied** is present but the HUD is still affected, the selected target/boundary or the contents of that target need further investigation; preserve the complete Detailed Log and a matching screenshot.

## Advanced MXAO notes

The runtime has specific support for the iMMERSE MXAO source when the effect filename is **MartysMods_MXAO.fx**.

### FRAMECOUNT uniforms

The FX front end recognizes scalar uniforms annotated with **source="framecount"** for the supported scalar types **bool**, **int**, **uint** and **float**. The Vulkan runtime updates these values once at the ReShade presentation boundary and stages them for the pass uniform upload. Boolean parity follows ReShade's convention: even frame values are true and odd values are false.

This is relevant to effects that alternate sampling patterns across frames, such as a Half Rate/checkerboard mode. For an iMMERSE MXAO diagnosis, compare the effect's Full Rate and Half Rate modes only after the depth input and camera reconstruction have been checked. If the source exposes **SHADING_RATE**, **0** selects Full Rate and **1** selects Half Rate. Full Rate may cost more GPU time; it is a diagnostic comparison, not a fix for incorrect depth.

### MXAO camera FOV

For **MartysMods_MXAO.fx**, the app automatically supplies **_MARTYSMODS_GLOBAL_FOV** when the preset does not define it manually. The automatic value is the effective vertical FOV recorded from the game's camera projection, including the app's FOV adjustment and Vert+ handling. If the projection value is invalid or unavailable, the runtime falls back to 60 degrees.

Do not calculate the automatic value by multiplying 60 degrees by the app's FOV factor. The camera projection value is used directly.

A manual value can be supplied as an effect-specific or root preprocessor definition. For an effect-specific override:

    [MartysMods_MXAO.fx]
    PreprocessorDefinitions=_MARTYSMODS_GLOBAL_FOV=75.0

The value **75.0** is only an example, not a recommended MHGU value. An effect-specific definition takes precedence over a root definition. Either explicit definition takes precedence over the automatic value. The shader's own default remains applicable when automatic MXAO handling is not used.

### MXAO isolation checklist

1. Load a preset with **MartysMods_MXAO.fx** as the only enabled effect.
2. Confirm that the exact package-relative source path resolves to the intended iMMERSE file.
3. Start with Full Rate if the effect exposes the SHADING_RATE option.
4. Check the depth capture status and pairing diagnostics, including colour/depth extents, format, mip/layer and sample count.
5. Inspect a static camera view with nearby geometry and a clear contact-shadow case. Ambient occlusion should remain local to geometry rather than darkening the whole image.
6. Compare Half Rate only after Full Rate is understood, and check a stationary view for temporal flicker.
7. Confirm the logged automatic FOV or the manual macro value before changing AO radius or strength.
8. Add ADOF and other effects only after MXAO works by itself.

A bound depth image or successful FX pass count is not proof that depth reconstruction, view positions or normals are correct. Do not use lower AO strength/radius to hide a depth, projection or frame-count mismatch.

## Render-target memory and performance

ReShade render-target allocations have a **256 MiB aggregate safety budget**. This is a guarded estimate for ReShade-owned targets, not a measurement of total physical GPU memory or the device's entire available VRAM.

When memory pressure prevents any technique from being retained, the runtime can retry at lower internal target scales in this order:

    100% → 75% → 67% → 50% → 40% → 33%

If one or more techniques have already loaded when the budget is reached, the runtime keeps those techniques and stops further allocations for the remaining effects in that attempt. If no technique survives, a retry may be scheduled after the outstanding Vulkan submission retires and deferred allocations are collected. If no scale succeeds, the renderer uses the original game image.

Screen-relative targets are scaled together. Fixed-size lookup, LUT and noise textures are not treated as screen-sized render targets. A lower internal scale can reduce memory use but may soften or change the appearance of an effect.

The first preset load can cause a temporary hitch while the app scans sources, preprocesses/compiles FX code, creates Vulkan pipelines, decodes textures and uploads resources. Large libraries increase scan work; more active techniques, passes and large render targets increase GPU and memory work.

For initial testing, enable only a few techniques, add depth effects after confirming DEPTH capture, and avoid stacking multiple DOF, sharpening or tonemapping effects until the basic preset is stable. Do not raise the fixed safety budget to force a heavy preset to load.

## Detailed Log and troubleshooting

Enable **Detailed Log** before importing or changing the pack and before reproducing a rendering problem. Importing or changing shader assets invalidates the library scan and causes a new scan. Turning Detailed Log on after a completed scan can report the cached manifest summary; it does not necessarily repeat the entire scan just to recreate earlier diagnostics.

Useful records include:

| Log record | What to inspect |
| --- | --- |
| **library inventory** / **library snapshot manifest** | Library root, FX/include/texture counts, duplicate groups, missing dependencies and scan duration |
| **preset source selection** / **preset technique skipped during resolution** | Selected FX source, ambiguous path, missing include or missing texture |
| **effect group rollback** / **technique skipped** | FX compile failure and which technique was isolated or skipped |
| **Vulkan preset ready** / **runtime ready** | Enabled, loaded and skipped techniques, passes, textures, target bytes, internal scale and depth requirement |
| **depth capture status** / **depth candidate rejected** | Depth source, pairing result, rejection reason, extents, format, mip/layer and sample count |
| **depth input ready** / **depth input unavailable** | Whether the ReShade pass received scene DEPTH |
| **technique skipped for missing depth** | The depth-dependent technique that was skipped while colour-only techniques continued |
| **technique execution rollback** | A pass failed and the technique's intermediate output was discarded |
| **memory budget reached** | The effect that reached the target budget and which earlier techniques were retained |
| **[vk-texbind]** / **[vk-texlabel]** | First-seen guest texture bindings and texture-label/resource changes |
| **[vk-pass-order]** | A bounded one-frame chronology of guest render passes, useful when investigating render-target order and possible HUD boundaries |

A practical diagnosis sequence:

1. **No visual change:** confirm that ReShade is the active renderer, at least one technique loaded, the runtime reports executed passes, and HDR10/frame generation are not bypassing the executor.
2. **MISSING technique:** check the installed package folder, the FX path after @, includes and external textures. Use an explicit package-relative path when filenames collide.
3. **UNSUPPORTED technique or compile failure:** disable that technique alone and test the remaining preset. The source may use a feature outside the Android implementation.
4. **Depth technique skipped:** inspect the depth capture status and candidate rejection reason. A missing attachment, mismatched colour/depth pair, unsupported resolve or invalid view means the technique does not have a usable scene-depth input for that frame.
5. **HUD receives ReShade:** inspect whether the frame reports **pre-HUD applied** or a fallback. For depth effects, also verify the pre-HUD depth pair and executed depth-technique count.
6. **Memory budget reached:** remove or disable high-cost effects and inspect the target bytes and internal scale.
7. **Stutter during initial activation:** compare scan, compile, pipeline creation and texture decode/upload work with later frames after initialization.

After reproducing the issue, use **System → Share log** and provide the complete log, selected preset name, imported pack name, scene (menu/gameplay/cutscene), device/GPU driver and a screenshot from the same test. Keep logs from different presets or builds separate.

## User-provided shader sources

Shader packs and presets are user-provided; the app does not bundle third-party ReShade libraries. Keep original package folders and upstream license/credit files intact, and follow each shader author's terms. The Android importer does not install desktop injector DLLs or add-ons.