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

## What this audit does not establish

A source file declaring a compute pass is only a candidate. Successful use still depends on the selected compile-time mode, effect includes and macros, ReShadeFX compiler support, exact texture formats, available depth/input resources, device feature bits, and the effect's pass ordering. This inventory does not claim every listed effect compiles or runs on every Android GPU.

No build, shader compilation, GitHub Actions workflow, or Android runtime test was run for this audit. The 1D image path is source-integrated but still needs compile and device validation. Final validation remains pending until explicitly requested.
