#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MHGU_RESHADEFX_NAME_MAX 128
#define MHGU_RESHADEFX_PATH_MAX 512
#define MHGU_RESHADEFX_RENDER_TARGETS 8

enum {
    MHGU_RESHADEFX_TEXTURE_USED_AS_SAMPLED = 1u,
    MHGU_RESHADEFX_TEXTURE_USED_AS_RENDER_TARGET = 2u,
    MHGU_RESHADEFX_TEXTURE_USED_AS_STORAGE = 4u,
    MHGU_RESHADEFX_TEXTURE_DECLARED_RENDER_TARGET = 8u
};

typedef struct MhguReshadeFx MhguReshadeFx;

/* Host-provided preprocessor environment. These mirror the public ReShade FX
 * macros while keeping the runtime independent of a desktop executable path. */
typedef struct {
    uint32_t buffer_width;
    uint32_t buffer_height;
    uint32_t vendor_id;
    uint32_t device_id;
    uint32_t renderer_id;
    uint32_t application_id;
    uint32_t buffer_color_format;      /* DXGI_FORMAT numeric value */
    uint32_t buffer_color_bit_depth;   /* ReShade convention: 8, 10, or 16 */
    uint32_t buffer_color_space;       /* 0 unknown, 1 sRGB, 2 scRGB, 3 HDR10 PQ, 4 HDR10 HLG */
} MhguReshadeFxEnvironment;

typedef struct {
    const char *name;
    const char *value;
} MhguReshadeFxMacroDefinition;

enum {
    MHGU_RESHADEFX_FRAMECOUNT_UNSUPPORTED = 0,
    MHGU_RESHADEFX_FRAMECOUNT_BOOL = 1,
    MHGU_RESHADEFX_FRAMECOUNT_INT = 2,
    MHGU_RESHADEFX_FRAMECOUNT_UINT = 3,
    MHGU_RESHADEFX_FRAMECOUNT_FLOAT = 4
};

typedef struct {
    char name[MHGU_RESHADEFX_NAME_MAX];
    uint32_t pass_count;
} MhguReshadeFxTechniqueInfo;

typedef struct {
    char name[MHGU_RESHADEFX_NAME_MAX];
    char vertex_entry[MHGU_RESHADEFX_NAME_MAX];
    char pixel_entry[MHGU_RESHADEFX_NAME_MAX];
    char compute_entry[MHGU_RESHADEFX_NAME_MAX];
    char render_targets[MHGU_RESHADEFX_RENDER_TARGETS][MHGU_RESHADEFX_NAME_MAX];
    uint32_t viewport_width;
    uint32_t viewport_height;
    uint32_t viewport_dispatch_z;
    uint32_t num_vertices;
    uint32_t flags;
    uint32_t topology;
    uint8_t render_target_write_mask[MHGU_RESHADEFX_RENDER_TARGETS];
    uint32_t stencil_read_mask;
    uint32_t stencil_write_mask;
    uint32_t stencil_reference;
    uint32_t stencil_comparison_func;
    uint32_t stencil_pass_op;
    uint32_t stencil_fail_op;
    uint32_t stencil_depth_fail_op;
    uint32_t blend_enable[MHGU_RESHADEFX_RENDER_TARGETS];
    uint32_t source_color_blend_factor[MHGU_RESHADEFX_RENDER_TARGETS];
    uint32_t dest_color_blend_factor[MHGU_RESHADEFX_RENDER_TARGETS];
    uint32_t color_blend_op[MHGU_RESHADEFX_RENDER_TARGETS];
    uint32_t source_alpha_blend_factor[MHGU_RESHADEFX_RENDER_TARGETS];
    uint32_t dest_alpha_blend_factor[MHGU_RESHADEFX_RENDER_TARGETS];
    uint32_t alpha_blend_op[MHGU_RESHADEFX_RENDER_TARGETS];
} MhguReshadeFxPassInfo;

typedef struct {
    char name[MHGU_RESHADEFX_NAME_MAX];
    char unique_name[MHGU_RESHADEFX_NAME_MAX];
    char semantic[MHGU_RESHADEFX_NAME_MAX];
    char source[MHGU_RESHADEFX_PATH_MAX];
    uint32_t width;
    uint32_t height;
    uint32_t depth;
    uint32_t levels;
    int32_t format;
    int32_t type;
    uint32_t render_target;
    uint32_t storage_access;
} MhguReshadeFxTextureInfo;

typedef struct {
    char name[MHGU_RESHADEFX_NAME_MAX];
    uint32_t offset;
    uint32_t size;
    int32_t scalar_type;
    uint32_t rows;
    uint32_t columns;
    uint32_t annotation_count;
    char source[MHGU_RESHADEFX_NAME_MAX];
    int32_t frame_count_kind;
} MhguReshadeFxUniformInfo;

typedef struct {
    char name[MHGU_RESHADEFX_NAME_MAX];
    int32_t type;
} MhguReshadeFxEntryPointInfo;

/* Parse and compile a ReShade FX effect to the Vulkan SPIR-V backend.
 * Includes are resolved relative to the effect file, its directory, and the supplied search paths.
 * Returns NULL on failure and writes a diagnostic into error_buffer. */
MhguReshadeFx *mhgu_reshade_fx_compile_file(const char *path,
                                            const MhguReshadeFxEnvironment *environment,
                                            const char *const *include_paths,
                                            size_t include_path_count,
                                            const MhguReshadeFxMacroDefinition *macro_definitions,
                                            size_t macro_definition_count,
                                            char *error_buffer,
                                            size_t error_capacity);
void mhgu_reshade_fx_destroy(MhguReshadeFx *effect);

size_t mhgu_reshade_fx_technique_count(const MhguReshadeFx *effect);
int mhgu_reshade_fx_get_technique(const MhguReshadeFx *effect,
                                  size_t index,
                                  MhguReshadeFxTechniqueInfo *out);
int mhgu_reshade_fx_get_pass(const MhguReshadeFx *effect,
                             size_t technique_index,
                             size_t pass_index,
                             MhguReshadeFxPassInfo *out);

size_t mhgu_reshade_fx_texture_count(const MhguReshadeFx *effect);
int mhgu_reshade_fx_get_texture(const MhguReshadeFx *effect,
                                size_t index,
                                MhguReshadeFxTextureInfo *out);
int mhgu_reshade_fx_get_texture_usage(const MhguReshadeFx *effect,
                                      size_t texture_index,
                                      const size_t *technique_indices,
                                      size_t technique_count,
                                      uint32_t *usage_out);
size_t mhgu_reshade_fx_uniform_count(const MhguReshadeFx *effect);
int mhgu_reshade_fx_get_uniform(const MhguReshadeFx *effect,
                                size_t index,
                                MhguReshadeFxUniformInfo *out);
size_t mhgu_reshade_fx_entry_point_count(const MhguReshadeFx *effect);
int mhgu_reshade_fx_get_entry_point(const MhguReshadeFx *effect,
                                    size_t index,
                                    MhguReshadeFxEntryPointInfo *out);

/* Pass flag bits returned by mhgu_reshade_fx_get_pass:
 * 1 = generate mipmaps, 2 = clear targets, 4 = sRGB output,
 * 8 = blending requested, 16 = stencil requested. */
typedef struct {
    uint32_t binding;
    uint32_t index;
} MhguReshadeFxBindingInfo;

typedef struct {
    char name[MHGU_RESHADEFX_NAME_MAX];
    char texture_name[MHGU_RESHADEFX_NAME_MAX];
    int32_t filter;
    int32_t address_u;
    int32_t address_v;
    int32_t address_w;
    float min_lod;
    float max_lod;
    float lod_bias;
    uint32_t srgb;
} MhguReshadeFxSamplerInfo;

typedef struct {
    char name[MHGU_RESHADEFX_NAME_MAX];
    char texture_name[MHGU_RESHADEFX_NAME_MAX];
    uint32_t level;
    int32_t type;
} MhguReshadeFxStorageInfo;

size_t mhgu_reshade_fx_sampler_count(const MhguReshadeFx *effect);
int mhgu_reshade_fx_get_sampler(const MhguReshadeFx *effect, size_t index,
                                MhguReshadeFxSamplerInfo *out);
size_t mhgu_reshade_fx_storage_count(const MhguReshadeFx *effect);
int mhgu_reshade_fx_get_storage(const MhguReshadeFx *effect, size_t index,
                                MhguReshadeFxStorageInfo *out);

size_t mhgu_reshade_fx_pass_texture_binding_count(const MhguReshadeFx *effect,
                                                   size_t technique_index, size_t pass_index);
int mhgu_reshade_fx_get_pass_texture_binding(const MhguReshadeFx *effect,
                                              size_t technique_index, size_t pass_index,
                                              size_t binding_index, MhguReshadeFxBindingInfo *out);
size_t mhgu_reshade_fx_pass_sampler_binding_count(const MhguReshadeFx *effect,
                                                   size_t technique_index, size_t pass_index);
int mhgu_reshade_fx_get_pass_sampler_binding(const MhguReshadeFx *effect,
                                              size_t technique_index, size_t pass_index,
                                              size_t binding_index, MhguReshadeFxBindingInfo *out);
size_t mhgu_reshade_fx_pass_storage_binding_count(const MhguReshadeFx *effect,
                                                   size_t technique_index, size_t pass_index);
int mhgu_reshade_fx_get_pass_storage_binding(const MhguReshadeFx *effect,
                                              size_t technique_index, size_t pass_index,
                                              size_t binding_index, MhguReshadeFxBindingInfo *out);

/* Copies a std140-compatible initial uniform block. Uninitialized uniforms are zeroed.
 * Returns 0 on success, -1 for invalid arguments/layout, and -2 for a small output buffer. */
int mhgu_reshade_fx_copy_uniform_storage(const MhguReshadeFx *effect,
                                         void *output, size_t output_capacity,
                                         size_t *required_capacity);
/* Applies one ReShade preset value to a named uniform in an existing std140 block.
 * Returns 0 when applied, 1 when the name is not a numeric uniform in this effect,
 * and -1 when the value or the target layout is invalid. */
int mhgu_reshade_fx_apply_uniform_value(const MhguReshadeFx *effect,
                                        const char *uniform_name,
                                        const char *value,
                                        void *uniform_storage,
                                        size_t storage_capacity);

/* Returns one entry point as native Vulkan SPIR-V words.
 * Query required_words with output=NULL and output_capacity_words=0 first.
 * Returns 0 on success, -1 for an unknown entry point/invalid SPIR-V,
 * and -2 when output_capacity_words is too small. */
int mhgu_reshade_fx_get_spirv(const MhguReshadeFx *effect,
                              const char *entry_point,
                              uint32_t *output,
                              size_t output_capacity_words,
                              size_t *required_words,
                              char *error_buffer,
                              size_t error_capacity);

#ifdef __cplusplus
}
#endif
