# User GLSL shaders

The in-game **Settings → Shader** page has two side-by-side subtabs: **GLSL** and **ReShade**. Switching subtabs only changes the visible manager; it does not activate or deactivate either renderer.

## Renderer selection and importing

The renderer is selected independently from each system's remembered files:

- `shaders/active.txt` remembers the last GLSL filename.
- `shaders/reshade_active.txt` remembers the last selected `.fx` effect.
- `shaders/active_preset.txt` remembers the last imported `.ini` preset.
- `shaders/active_system.txt` selects the live renderer: `builtin`, `glsl`, or `reshade`.
- `shaders/active_reshade_kind.txt` records whether the active ReShade choice is a direct FX effect or an INI preset.

Selecting a GLSL shader activates GLSL and disables ReShade. Selecting a ReShade effect or preset activates ReShade and disables GLSL. **Use built-in renderer** disables both custom renderers without deleting their remembered selections. Merely switching between the two UI subtabs does not change the active renderer.

The GLSL subtab imports `.glsl` files. The ReShade subtab's primary import action accepts one `.ini` preset. It stores the preset under `shaders/presets/`, reads its `[TECHNIQUES]`, `TechniqueSorting`, `EffectSearchPaths`, `TextureSearchPaths`, and parameter sections, then scans the shader library for referenced effect sources. A separate action can still import one `.fx` file directly. The Android importer also accepts a shader-pack `.zip`, extracts supported `.fx`, `.fxh`, texture, and `.ini` assets under `shaders/presets/<pack>/`, preserves their relative folder structure, and rejects absolute paths, `..` traversal, oversized entries, and unrelated executable files.

**An INI preset does not contain shader source code.** Its referenced `.fx` files, `.fxh` includes, and external textures must be available separately in the shader library or in the configured search paths. The manager reports each technique as:

- **AVAILABLE** — an effect source exposing the technique was found, its dependencies were found, and the vendored FX compiler accepted it. This is source/compiler availability; it does not mean the Vulkan effect pass is currently rendered.
- **MISSING** — the effect source or a dependency such as an include or external texture was not found.
- **UNSUPPORTED** — the discovered source could not be parsed/compiled by the current ReShade FX compiler.

Technique toggles update the matching entry in `[TECHNIQUES]` in the imported INI. The original preset is retained in `shaders/presets/`; the ReShade page lists saved presets so they can be switched without importing them again. Installed effects are grouped by their library subfolder. Importing or changing shader assets invalidates the dependency cache and triggers a new scan. Search-path values are resolved relative to the preset and shader library, plus any usable paths configured in the INI.

## Current ReShade runtime status

The native ReShade FX compiler front end is vendored from the official ReShade source tree (BSD-3-Clause, pinned at `e28ef90f8179f72b4b1dc6b1512c255b0348b6dd`). The runtime wrapper can preprocess an `.fx` file and its relative `.fxh` includes, parse technique/pass declarations, expose uniforms and texture metadata, and generate Vulkan-semantics GLSL for individual shader entry points. The preset parser and dependency scanner now read INI technique configuration and validate discovered effect sources.

This remains a **preset/import/compiler foundation, not complete ReShade rendering support**. The Vulkan renderer still uses the existing single-pass presentation shader for GLSL. ReShade techniques are listed and their INI enablement can be changed, but the Vulkan multi-pass executor, intermediate render targets, pass pipelines, texture/sampler/uniform descriptors, live parameter editor, and full texture loading are not yet connected. Consequently, selecting a ReShade effect or preset does not currently apply its visual effect to the game image. The app's Android implementation does not use the Windows ReShade DLL injector or add-on DLLs.

## Switching and importing without restarting

Renderer selection is written to `active_system.txt` and checked by the presentation renderer on the next presented frame. When the active renderer is not GLSL, the custom GLSL module is bypassed and the built-in presentation path is used until the ReShade Vulkan runtime is connected. The last GLSL filename remains saved for later activation. No restart is required to change the stored renderer selection.

## Vulkan GLSL interface

Use Vulkan GLSL 450:

```glsl
#version 450
layout(set = 0, binding = 0) uniform sampler2D t;
layout(set = 0, binding = 1) uniform sampler2D depthTex; // optional scene depth
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 o;

void main() {
    o = texture(t, uv);
}
```

- `t` is the resolved final game image, including the game's 2D HUD. The original HUD pixels are restored after the custom shader runs.
- `depthTex` is optional scene depth paired with the presented colour target. It contains raw device depth in the range 0..1, not linearized eye-space distance. Sample its value from the `.r` component.
- `hudMask` is an optional renderer-generated mask at **set 0, binding 3**. Its red channel is 1 for pixels belonging to the game's 2D HUD and 0 for scene pixels. Declare it when the shader needs to exclude HUD pixels from blur/filter sampling; binding 3 is reserved for this sampler.
- `uv` is the fullscreen texture coordinate shared by the colour, depth and HUD-mask inputs.
- `o` is the final output pixel colour.
- The fragment entry point must be `main`; source files are limited to 2 MB.

When a matching scene depth target is available, the renderer binds it to `depthTex` and resolves supported multisampled depth before presentation. A 1×1 fallback texture is bound when depth capture or view creation is unavailable. With a custom GLSL shader active in SDR, the log reports `[shader] depthTex: BOUND` or `FALLBACK`, the rejection reason, target dimensions and formats, sample count, depth aspect, and active colour attachments. These diagnostic messages are emitted when the reported state changes, rather than every frame.

Raw device depth must be linearized by the shader before using it as eye-space distance. Do not assume a near/far plane, forward/reversed-Z convention, or identical depth availability in every menu, loading, cutscene or gameplay scene. The custom shader runs on the final game image, then the renderer composites the original 2D HUD pixels back over its result using a mask built from the HUD quad transforms. The mask expands each quad's transformed bounds slightly to retain antialiased edges; transparent parts inside a quad's rectangle may also be preserved. For blur effects, sample `hudMask` and reject HUD pixels both at the output coordinate and in neighbouring taps, so HUD colours do not bleed into nearby scene pixels. If a compatible mask cannot be captured for a frame, custom GLSL is bypassed for that frame and the original image is presented instead. The Forge overlay is drawn afterward. The depth input remains scene depth and does not provide camera near/far uniforms or a separate depth prepass.

## Editable shader parameters

A shader can expose up to 16 controls to **Settings → Shader**. Add one annotation comment per parameter:

```glsl
#version 450

// @param saturation float 1.18 0.0 2.0 0.01 Saturation
// @param enabled bool 1 0 1 1 Enable effect
// @param quality int 2 1 4 1 Quality
```

The format is:

```text
// @param <name> <type> <default> <minimum> <maximum> <step> <display label>
```

Supported types are `float`, `int`, and `bool`. Names must be GLSL-style identifiers. The label is shown in the menu; if omitted, the parameter name is used. A float or integer appears as an adjustable number row; a boolean appears as a toggle. Values are clamped to the declared range. Integer values and steps are rounded to whole numbers. Use a minimum lower than the maximum and a positive step.

The app injects a uniform block at **set 0, binding 2** when at least one valid annotation exists. Do not declare another resource at that binding in the same shader. **Set 0, binding 3 is reserved for the optional `sampler2D hudMask` input** described above. The app also defines a macro for each parameter; use `PARAM_<name>` in GLSL rather than reading the injected block yourself:

```glsl
#version 450
// @param saturation float 1.18 0.0 2.0 0.01 Saturation

layout(set = 0, binding = 0) uniform sampler2D t;
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 o;

void main() {
    vec4 color = texture(t, uv);
    float luma = dot(color.rgb, vec3(0.2126, 0.7152, 0.0722));
    vec3 result = mix(vec3(luma), color.rgb, PARAM_saturation);
    o = vec4(clamp(result, 0.0, 1.0), color.a);
}
```

Parameter changes are sent through a Vulkan uniform buffer on the next presented frame. They do not recompile the shader or rebuild its pipeline. Each shader's values are saved separately in a sidecar file named `<shader>.params` (for example, `saturation.glsl.params`) and restored when that shader is loaded again. **Reset shader parameters** restores the defaults declared in the GLSL source. Parameters do not rewrite the original `.glsl` file.

Only annotated `float`, `int`, and `bool` values are exposed by this interface. Arbitrary GLSL local variables and user-defined uniform blocks are not automatically reflected into controls.



The repository includes [an MHGU World-style DoF example with 16 editable controls](../examples/glsl/mhgu_world_style_v5_3_dof_controls.glsl). It declares `hudMask`, skips masked pixels in its DoF centre and blur taps, and relies on the renderer to restore the original HUD pixels after processing. Its `DOF_FALLBACK` option is off by default: when scene depth is unavailable, the example leaves the scene sharp instead of applying a full-screen tilt-shift blur. `SCENE_EDGE_PROTECT` is an optional edge safeguard for high-contrast edges in the 3D scene.

## ReShade FX integration status

The native ReShade FX compiler front end is now vendored from the official ReShade source tree (BSD-3-Clause, pinned at `e28ef90f8179f72b4b1dc6b1512c255b0348b6dd`). The runtime wrapper can preprocess an `.fx` file and its relative `.fxh` includes, parse technique/pass declarations, expose uniforms and texture metadata, and generate Vulkan-semantics GLSL for individual shader entry points.

This is the compiler/metadata foundation, **not complete ReShade rendering support yet**. The renderer still uses the existing single-pass presentation shader. The next integration work must execute the parsed techniques and their passes, allocate and recycle intermediate render targets, bind effect textures/samplers/uniform buffers, expose technique enablement and parameter annotations, and load `.ini` presets. Add-on DLLs and Windows injector hooks are not part of the Android port.

Until the Vulkan pass runtime and preset loader are complete, the existing `.glsl` workflow remains unchanged and an imported `.fx` file will not yet render on screen. In SDR, the active custom GLSL shader replaces the built-in colour/PS1 presentation filters; HDR continues to use the built-in HDR path.
