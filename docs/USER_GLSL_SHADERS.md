# User GLSL shaders

The in-game **Settings → Shader** page has two subtabs: **GLSL** and **ReShade**. Switching subtabs changes the visible manager only; it does not change the active renderer.

## Renderer selection and importing

Renderer selection is stored separately from each system's remembered files:

| File | Purpose |
| --- | --- |
| `shaders/active.txt` | Last selected GLSL filename |
| `shaders/reshade_active.txt` | Last selected direct ReShade `.fx` effect |
| `shaders/active_preset.txt` | Last selected ReShade `.ini` preset |
| `shaders/active_system.txt` | Active renderer: `builtin`, `glsl` or `reshade` |
| `shaders/active_reshade_kind.txt` | Whether the ReShade selection is a direct FX effect or an INI preset |

Selecting a GLSL shader activates GLSL and disables ReShade. Selecting a ReShade effect or preset activates ReShade and disables GLSL. **Use built-in renderer** disables both custom renderers without deleting their remembered selections.

The GLSL subtab imports one `.glsl` source file. The ReShade subtab imports an INI preset, an individual `.fx` effect or a shader-pack ZIP. ReShade presets and effect libraries are stored separately. A ZIP pack is installed under `shaders/library/<pack-name>/`; a preset INI is stored under `shaders/presets/`. Importing a pack preserves its folder hierarchy and expands nested ZIPs into matching subfolders. The importer rejects unsafe paths, duplicate paths, unreadable or empty retained files and packages that exceed the configured safety limits.

**A ReShade INI does not include the shader source code.** The referenced `.fx` files, `.fxh` includes and required external textures must be installed separately. ReShade effect resolution, package-relative paths, duplicate filename handling, Vulkan support, partial technique loading, scene depth, memory limits and Detailed Log troubleshooting are documented in the dedicated [ReShade user guide](USER_RESHADE_GUIDE.md).

## Switching and importing without restarting

Renderer selection is stored in `active_system.txt` and checked by the presentation renderer on the next presented frame. No restart is required to switch between the built-in renderer, GLSL and ReShade. The last GLSL filename, direct ReShade effect and ReShade preset selection remain remembered when another renderer is active.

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

## ReShade

For current ReShade import instructions, preset format, shader-library resolution, Android Vulkan runtime support and troubleshooting, see the [ReShade user guide](USER_RESHADE_GUIDE.md).
