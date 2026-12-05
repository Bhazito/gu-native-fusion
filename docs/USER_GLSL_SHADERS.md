# User GLSL shaders

The in-game **Settings → Shader** page has two manager subtabs: **GLSL** and **ReShade**. Changing the visible subtab does not by itself change the active renderer. GLSL shaders use the app's native Vulkan presentation path.

## Renderer selection and importing

Renderer selection is independent of the last selected file in each manager.

| Marker file | Purpose |
| --- | --- |
| **shaders/active.txt** | Last selected GLSL shader filename |
| **shaders/reshade_active.txt** | Last selected direct ReShade FX effect |
| **shaders/active_preset.txt** | Last selected ReShade INI preset |
| **shaders/active_system.txt** | Active renderer: **builtin**, **glsl** or **reshade** |
| **shaders/active_reshade_kind.txt** | Whether ReShade is using a direct FX effect or an INI preset |

Selecting a GLSL shader activates GLSL and disables ReShade. Selecting a ReShade effect or preset activates ReShade and disables GLSL. **Use built-in renderer** disables both custom renderers without deleting their saved selections.

The GLSL manager imports one **.glsl** source file. The ReShade manager imports a preset **.ini**, an individual **.fx** effect or a shader-pack **.zip**. ReShade presets and shader sources are stored separately:

- Shader-pack ZIP contents are installed under **shaders/library/<pack-name>/**.
- Preset INI files are stored under **shaders/presets/**.

The ZIP importer preserves the pack's internal folder structure and expands nested ZIPs into corresponding subfolders. It validates paths and extracted files and enforces archive size and entry limits. Import completion confirms that the files passed validation; it does not confirm that every FX effect is supported by the Android Vulkan runtime.

A ReShade INI is not a shader pack. The FX files, include files and external textures referenced by a preset must also be installed. See the [ReShade user guide](USER_RESHADE_GUIDE.md) for the supported pack layout, dependency resolution, preset syntax and runtime limitations.

## Switching renderers

The active renderer is checked at the presentation boundary, so switching between the built-in renderer, GLSL and ReShade does not require an app restart. The last selected GLSL file and ReShade effect or preset remain remembered when another renderer is active.

## Vulkan GLSL interface

Write fragment shaders in Vulkan GLSL 450. The fragment entry point must be named **main**. The imported GLSL source file must not exceed 2 MiB.

    #version 450
    layout(set = 0, binding = 0) uniform sampler2D t;
    layout(set = 0, binding = 1) uniform sampler2D depthTex; // optional scene depth
    layout(location = 0) in vec2 uv;
    layout(location = 0) out vec4 o;

    void main() {
        o = texture(t, uv);
    }

The shader interface is:

| Binding / symbol | Meaning |
| --- | --- |
| **set 0, binding 0 — t** | Resolved game colour image presented to the custom shader |
| **set 0, binding 1 — depthTex** | Optional scene depth image; raw device depth, not linear eye-space distance |
| **uv** | Fullscreen texture coordinate |
| **o** | Final output pixel colour |

Important image and depth behaviour:

- **t includes the game's 2D HUD.** A GLSL effect that changes the sampled colour image also changes HUD pixels. The Forge overlay is drawn afterward, but the game HUD is not separately composited after the custom GLSL pass.
- **depthTex is optional.** The renderer attempts to bind a matching scene-depth image when the shader uses it. If capture or view creation is unavailable, a 1×1 fallback depth texture is bound; the fallback is not fabricated scene depth.
- **depthTex contains raw device depth in the 0..1 range.** Read the red component and linearize it in the shader before treating it as eye-space distance.
- Do not assume a particular near/far plane, forward-Z or reversed-Z convention, or that depth is available in every menu, loading screen, cutscene and gameplay scene.
- The renderer resolves supported multisampled depth before presentation. Unsupported depth formats or views can make the input unavailable.

When a user GLSL shader is active in SDR, Detailed Log reports whether depthTex is **BOUND** or **FALLBACK**, along with the rejection reason and relevant target dimensions, formats, sample count and depth aspect. These state diagnostics are emitted when the reported state changes, not continuously every frame.

There is no separate depth pre-pass and the depth input does not provide camera near/far uniforms. If a depth-based effect looks incorrect, confirm the actual depth status first and validate the depth convention and reconstruction against the game scene.

## Editable shader parameters

A GLSL file can expose up to **16** controls in **Settings → Shader**. Add one annotation comment for each parameter. The annotation must contain a name, type, default, minimum, maximum and positive step:

    #version 450

    // @param saturation float 1.18 0.0 2.0 0.01 Saturation
    // @param enabled bool 1 0 1 1 Enable effect
    // @param quality int 2 1 4 1 Quality

The required format is:

    // @param <name> <type> <default> <minimum> <maximum> <step> <display label>

Supported type tokens are lowercase **float**, **int** and **bool**. Parameter names must be unique GLSL-style identifiers. The display label is optional; when omitted, the parameter name is shown.

- **float** values use the declared minimum, maximum and step.
- **int** values are rounded to whole numbers. Their minimum and maximum are rounded inward, and their step is rounded to at least 1.
- **bool** values are represented as 0 or 1.
- The default value must be finite and inside the declared range. The minimum must be lower than the maximum and the step must be greater than zero.

When at least one valid annotation is found, the app injects a uniform block at **set 0, binding 2** and generates a **PARAM_<name>** macro for each annotation. Use that macro in shader code instead of declaring or reading the injected block yourself. Do not declare another resource at set 0, binding 2 in a shader that uses these controls.

Example:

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

Parameter changes are uploaded through a Vulkan uniform buffer on the next presented frame. They do not recompile the shader or rebuild its pipeline. Each shader's values are stored separately in a sidecar file named **<shader>.params**; for example, **saturation.glsl.params**. Values are restored when that shader is loaded again. **Reset shader parameters** restores the defaults from the source annotations. Parameter changes do not rewrite the original GLSL file.

Only annotated float, int and bool parameters are exposed. Arbitrary GLSL variables and user-defined uniform blocks are not automatically reflected into menu controls.

## ReShade

For ReShade-specific import, preset, dependency, depth, HUD-protection and troubleshooting instructions, continue to the [ReShade user guide](USER_RESHADE_GUIDE.md).