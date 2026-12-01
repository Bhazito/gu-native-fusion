# User GLSL shaders

The in-game **Settings → Shader** page has a **Shader format** selector for **GLSL** and **ReShade FX**. The GLSL list manages runnable Vulkan GLSL 450 single-pass fragment shaders; the ReShade FX list manages imported `.fx` effects. Android and desktop file pickers accept both extensions. ReShade FX files can be selected and their choice is remembered, but they are not rendered yet because the Vulkan technique/pass executor is still being integrated.

## Switching and importing without restarting

Choose **GLSL** or **ReShade FX** in **Settings → Shader → Shader format**. **Add shader file** opens the platform file picker and copies a `.glsl` or `.fx` file into `shaders/`. Imported ReShade FX files switch the list to ReShade FX and are marked **SELECTED**; this is a stored choice only and does not apply the effect to the game image yet. GLSL files retain the existing **ACTIVE** and hot-reload behaviour. Use the remove control beside a file to delete it.

Selecting, disabling, removing, or replacing the active shader is detected by the renderer and applied on the next presented frame. It does not require restarting the game. On Android, tap a shader row to select it; press and hold the row to open a separate removal confirmation. On Windows, use the row's remove control. The **Edit shader parameters** row opens a dedicated page for the active shader's annotated values. Shaders are stored in `shaders/`; `shaders/active.txt` records the selected basename. The renderer compiles changed source on the render thread and retires the previous presentation pipeline after submitted GPU work is idle.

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
