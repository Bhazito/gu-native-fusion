#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MHGU_RESHADE_PRESET_MAX_TECHNIQUES 256
#define MHGU_RESHADE_PRESET_PATH_MAX 1024
#define MHGU_RESHADE_PRESET_NAME_MAX 128
#define MHGU_RESHADE_PRESET_MAX_SEARCH_PATHS 32
#define MHGU_RESHADE_PRESET_MAX_PARAMETERS 2048
#define MHGU_RESHADE_PRESET_MAX_PREPROCESSOR_DEFINITIONS 512
#define MHGU_RESHADE_PRESET_SECTION_MAX 128
#define MHGU_RESHADE_PRESET_PARAMETER_NAME_MAX 128
#define MHGU_RESHADE_PRESET_PARAMETER_VALUE_MAX 256

typedef struct {
    char effect_path[MHGU_RESHADE_PRESET_PATH_MAX];
    char technique_name[MHGU_RESHADE_PRESET_NAME_MAX];
} MhguReshadePresetTechnique;

typedef struct {
    char section[MHGU_RESHADE_PRESET_SECTION_MAX];
    char name[MHGU_RESHADE_PRESET_PARAMETER_NAME_MAX];
    char value[MHGU_RESHADE_PRESET_PARAMETER_VALUE_MAX];
} MhguReshadePresetParameter;

typedef struct {
    char section[MHGU_RESHADE_PRESET_SECTION_MAX];
    char name[MHGU_RESHADE_PRESET_PARAMETER_NAME_MAX];
    char value[MHGU_RESHADE_PRESET_PARAMETER_VALUE_MAX];
} MhguReshadePresetPreprocessorDefinition;

/* Resolves enabled [TECHNIQUES] entries in TechniqueSorting order. Returns 1
 * on success, 0 when no techniques are enabled, and -1 on parse/resolution errors. */
int mhgu_reshade_preset_resolve_runtime(
    const char *preset_path,
    const char *shader_root,
    MhguReshadePresetTechnique *items,
    size_t item_capacity,
    size_t *item_count,
    char (*include_paths)[MHGU_RESHADE_PRESET_PATH_MAX],
    size_t include_capacity,
    size_t *include_count,
    char (*texture_paths)[MHGU_RESHADE_PRESET_PATH_MAX],
    size_t texture_capacity,
    size_t *texture_count,
    MhguReshadePresetParameter *parameters,
    size_t parameter_capacity,
    size_t *parameter_count,
    MhguReshadePresetPreprocessorDefinition *preprocessor_definitions,
    size_t preprocessor_definition_capacity,
    size_t *preprocessor_definition_count,
    uint64_t *cache_generation,
    char *error_buffer,
    size_t error_capacity);

#ifdef __cplusplus
}
#endif
