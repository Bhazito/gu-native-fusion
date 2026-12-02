# ReShade / GShade Compute Library Compatibility Audit

**Audit date:** 2026-12-02  
**Repository branch:** `feature/glsl-reshade-shader-manager`  
**Scope:** source-level inventory of the supplied `GShade.Latest (1).zip`, `reshade external library.zip`, and the nested effect archives. This is not a compile or device-compatibility certification.

## Inventory

| Package | FX files | Files declaring compute passes |
|---|---:|---:|
| GShade.Latest (1).zip | 318 | 13 |
| AstrayFX-master.zip | 13 | 0 |
| SweetFX-master.zip | 28 | 0 |
| iMMERSE-main.zip | 6 | 3 |
| qUINT-master.zip | 7 | 0 |
| reshade-shaders-main.zip | 15 | 0 |
| stormshade-master.zip | 145 | 0 |

The external library archive contains the six nested ZIP packages shown above. The GShade archive has thirteen `ComputeShader =` effect files. The iMMERSE archive adds three.

## Compute effect inventory

### No active atomic operation found in the source scan

| Package | Effect | Source notes |
|---|---|---|
| GShade | `Bessel_Bloom.fx` | Multi-pass horizontal/vertical compute filters |
| GShade | `BilateralCS.fx` | Horizontal/vertical compute filters |
| GShade | `ColorSort_CS.fx` | Uses `groupshared` arrays |
| GShade | `GaussianBlurCS.fx` | Uses `groupshared` samples |
| GShade | `LocalContrastCS.fx` | Horizontal/vertical compute filters |
| GShade | `SharpContrast.fx` | Has a compute path and groupshared data; `SHARP_CONTRAST_COMPUTE` defaults to 0 |
| iMMERSE | `MartysMods_FILMGRAIN.fx` | Three ordered compute passes plus a final graphics resolve; uses internal `texture1D` state (`R32U`) and 2D working textures; no atomic call found |
| iMMERSE | `MartysMods_MXAO.fx` | Compute path; no atomic call found |

### Workgroup / groupshared atomics

| Package | Effect | Source operation |
|---|---|---|
| GShade | `Frequency_CS.fx` | `atomicMax` on groupshared `overlap` |
| GShade | `Gravity_CS.fx` | `atomicMax` on groupshared `max_str` |
| GShade | `ReVeil.fx` | `atomicMax` on groupshared `maximum` |
| GShade | `VRS_Map.fx` | `atomicMax` on groupshared difference arrays |
| GShade | `CMAA_2.fx` | `atomicAdd` on groupshared counters |
| GShade | `ContrastStretch.fx` | `atomicAdd` on groupshared histogram/counters; `CONTRAST_COMPUTE` defaults to 0 |
| iMMERSE | `MartysMods_SMAA.fx` | `atomicAdd` on groupshared counters |

These operations are eligible for the Workgroup-storage-class atomic path. The SPIR-V inspector rejects an atomic when its pointer cannot be traced to Workgroup storage.

### Storage-image atomics

| Package | Effect | Source details |
|---|---|---|
| GShade | `RealLongExposure.fx` | `storage<uint> STOR_SyncCount` references `TEX_SyncCount`, declared as `R32U`; compute path calls `atomicAdd` and `atomicExchange` |

The Vulkan executor admits this case only when SPIR-V tracing resolves the atomic pointer to a descriptor-set-2 storage-image binding and the actual Vulkan format reports `VK_FORMAT_FEATURE_STORAGE_IMAGE_ATOMIC_BIT`. Each such binding is checked against the ReShade storage metadata after SPIR-V reflection. Storage-buffer atomics and unknown pointer provenance remain rejected.

## Resource and macro compatibility notes

- The host supplies `__RESHADE__ = 60800` and a Vulkan renderer ID derived from the active Vulkan API version. The iMMERSE common include therefore enables its compute-supported branch on Vulkan renderer IDs. GShade effects still apply their own renderer/version checks and per-effect macros.
- `MartysMods_FILMGRAIN.fx` orders `TrackState`, `UpdateiCDF`, and `AnalogGrain` compute passes before its `Resolve` graphics pass. Its state texture is a 1D `R32U` storage/sampled image; the other working textures are 2D. This makes it a direct candidate for the new 1D image path, subject to the actual compiler/device checks at runtime.
- `MartysMods_MXAO.fx` and `MartysMods_SMAA.fx` declare a `DEPTH` semantic. The runtime can bind the paired scene depth captured from the game, but their suitability depends on depth capture being available and on the effect's depth orientation/reversal assumptions matching the game's buffer.
- `VRS_Map.fx` can generate a VRS map texture, but the current runtime does not enable a Vulkan fragment-shading-rate attachment or command path. Producing the map alone does not activate variable-rate shading in the game.
- The current ReShadeFX preprocessor does not synthesize every desktop host feature. External texture paths, depth macros, effect-specific includes, and optional VRS/depth assumptions still need to be valid for each imported effect.

## Executor coverage

The current Android Vulkan ReShade executor supports:
- Compute entry points with a fixed SPIR-V `LocalSize` declaration.
- Device-limit-checked X/Y/Z dispatch group counts.
- Ordinary sampled-image and UBO bindings.
- Typed, single-sample 1D and 2D storage images with explicit supported formats (1D is restricted to internal storage textures, not render targets or external image imports).
- 1D/2D sampled-image views with SPIR-V image-dimension matching against the ReShade texture declaration.
- Workgroup-scoped atomics when pointer provenance resolves to SPIR-V `StorageClassWorkgroup`.
- Storage-image atomics only for a reflected set-2 binding whose Vulkan format exposes `VK_FORMAT_FEATURE_STORAGE_IMAGE_ATOMIC_BIT`.

The executor still rejects:
- Storage-buffer atomics and atomics with unknown pointer provenance.
- Storage buffers, formatless storage images, 3D storage images and multisample storage images.
- 1D render targets and externally loaded 1D image files.
- A texture read and written by the same compute dispatch (feedback alias).
- Unsupported descriptor sets, resource types, graphics-only pass state, or device-limit violations.

A compute pass writes its declared storage image. A final compute pass does not automatically become the presented color image; effects that expect a displayed result should provide their later graphics/pixel pass.

## Compatibility notes for the supplied ReShadePreset.ini

The earlier supplied `ReShadePreset.ini` has twelve entries in its root `Techniques=` list. `TechniqueSorting=` is a much larger selectable/order list and does not mean every listed effect is enabled:

1. `PCGI_One@RadiantGI.fx`
2. `ContrastAdaptiveSharpen@CAS.fx`
3. `MXAO@qUINT_mxao.fx`
4. `Lightroom@qUINT_lightroom.fx`
5. `Unsharp@Unsharp.fx`
6. `ReflectiveBumpmapping@ReflectiveBumpMapping.fx`
7. `SMAA@SMAA.fx`
8. `SSR@qUINT_ssr.fx`
9. `AmbientLight@AmbientLight.fx`
10. `BloomAndLensFlares@Bloom.fx`
11. `Clarity@Clarity.fx`
12. `MartysMods_MXAO@MartysMods_MXAO.fx`

The effect files are present across the supplied GShade archive and nested AstrayFX, iMMERSE, and qUINT archives. The external-library wrapper itself contains six nested ZIP files; the library scanner sees extracted `.fx` files on disk, not an `.fx` file hidden inside an unextracted nested ZIP. Import/extract the relevant inner packages individually.

The preset resolver now adds bounded, deterministic fallback include/texture search roots for conventional `Shaders`, `ComputeShaders`, `Textures`, `Include`, and `Shader Library` folders below `shaders/library`. It also prefers same-named effect candidates whose dependencies are complete and whose ReShadeFX source compilation succeeds. This specifically addresses effects split across packages (for example, an AstrayFX effect including a GShade compute helper). It does not guarantee Vulkan pipeline creation or Android execution.

### Depth and compute requirements

- `RadiantGI`, qUINT MXAO/SSR, and MartysMods MXAO use scene depth. The runtime captures the game's paired depth image and falls back to the unmodified game image while depth is unavailable. Depth orientation/reversal still needs verification against the actual game buffer.
- `MartysMods_MXAO.fx` selects its compute path for the host's Vulkan renderer ID. Its storage-image formats and the device's `shaderStorageImageExtendedFormats` capability must be supported by the GPU.
- HDR presentation and frame generation bypass the current ReShade executor.

### Resolution and memory budget

The Vulkan ReShade target budget is 192 MiB. At 2756×1268, a lower-bound estimate from just the two enabled AO effects and the two internal ping-pong backbuffers is:

| Resource group | Estimated allocation |
|---|---:|
| MartysMods MXAO's six full-resolution working images | 126.64 MiB |
| qUINT MXAO's five targets (including the current conservative mip estimate) | 93.32 MiB |
| Two ReShade RGBA8 backbuffers | 26.66 MiB |
| **Subtotal before the other ten effects and external textures** | **246.62 MiB** |

This is an estimate using the declared formats and the executor's current target-budget accounting, not a measurement from the device. It already exceeds the 192 MiB limit, so the full preset at native output size is likely to be rejected before execution.

For the first device test, use SDR, disable frame generation, turn FSR off so ReShade receives the scaled game image rather than an FSR-upscaled output, and start with the game RenderScale at 25%. The three groups above then scale to about 15.41 MiB by pixel area; other effect targets and external textures are additional, so the log's actual `target_bytes` remains authoritative. A 50% test would put those three groups at about 61.66 MiB and is a possible later step once the 25% run is stable.

## What this audit does not establish

A source file declaring a compute pass is only a candidate. Successful use still depends on the selected compile-time mode, effect includes and macros, ReShadeFX compiler support, exact texture formats, available depth/input resources, device feature bits, and the effect's pass ordering. This inventory does not claim every listed effect compiles or runs on every Android GPU.

No build, shader compilation, GitHub Actions workflow, or Android runtime test was run for this audit. The 1D image path is source-integrated but still needs compile and device validation. Final validation remains pending until explicitly requested.
