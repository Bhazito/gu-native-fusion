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
| iMMERSE | `MartysMods_FILMGRAIN.fx` | Compute path; no atomic call found |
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

## Executor coverage

The current Android Vulkan ReShade executor supports:
- Compute entry points with a fixed SPIR-V `LocalSize` declaration.
- Device-limit-checked X/Y/Z dispatch group counts.
- Ordinary sampled-image and UBO bindings.
- Typed, single-sample 2D storage images with explicit supported formats.
- Workgroup-scoped atomics when pointer provenance resolves to SPIR-V `StorageClassWorkgroup`.
- Storage-image atomics only for a reflected set-2 binding whose Vulkan format exposes `VK_FORMAT_FEATURE_STORAGE_IMAGE_ATOMIC_BIT`.

The executor still rejects:
- Storage-buffer atomics and atomics with unknown pointer provenance.
- Storage buffers, formatless storage images, 3D storage images and multisample storage images.
- A texture read and written by the same compute dispatch (feedback alias).
- Unsupported descriptor sets, resource types, graphics-only pass state, or device-limit violations.

A compute pass writes its declared storage image. A final compute pass does not automatically become the presented color image; effects that expect a displayed result should provide their later graphics/pixel pass.

## What this audit does not establish

A source file declaring a compute pass is only a candidate. Successful use still depends on the selected compile-time mode, effect includes and macros, ReShadeFX compiler support, exact texture formats, available depth/input resources, device feature bits, and the effect's pass ordering. This inventory does not claim every listed effect compiles or runs on every Android GPU.

No build, shader compilation, GitHub Actions workflow, or Android runtime test was run for this audit. Final validation remains pending until explicitly requested.
