#include "reshade_fx.h"
#include "diag.h"

#include <algorithm>
#include <chrono>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <vector>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <exception>
#include <filesystem>
#include <memory>
#include <new>
#include <string>

#include "effect_codegen.hpp"
#include "effect_parser.hpp"
#include "effect_preprocessor.hpp"

struct MhguReshadeFx {
    std::filesystem::path source_path;
    std::unique_ptr<reshadefx::codegen> backend;
};

namespace {

void copy_text(char *destination, size_t capacity, const std::string &source) {
    if (!destination || capacity == 0) return;
    const size_t count = std::min(capacity - 1, source.size());
    if (count) std::memcpy(destination, source.data(), count);
    destination[count] = '\0';
}

void copy_text(char (&destination)[MHGU_RESHADEFX_NAME_MAX], const std::string &source) {
    copy_text(destination, sizeof destination, source);
}

std::string format_number(uint32_t value) {
    return std::to_string(value ? value : 1);
}

} // namespace

extern "C" {

MhguReshadeFx *mhgu_reshade_fx_compile_file(const char *path,
                                            const MhguReshadeFxEnvironment *environment,
                                            const char *const *include_paths,
                                            size_t include_path_count,
                                            const MhguReshadeFxMacroDefinition *macro_definitions,
                                            size_t macro_definition_count,
                                            char *error_buffer,
                                            size_t error_capacity) {
    const auto compile_started = std::chrono::steady_clock::now();
    if (error_buffer && error_capacity) error_buffer[0] = '\0';
    diag_log_detail("[shader][reshade][detail] FX compiler begin source=%s include_paths=%zu environment=%ux%u vendor=%#x device=%#x\n",
                    path ? path : "<null>", include_path_count,
                    environment ? environment->buffer_width : 0,
                    environment ? environment->buffer_height : 0,
                    environment ? environment->vendor_id : 0,
                    environment ? environment->device_id : 0);
    if (!path || !*path) {
        copy_text(error_buffer, error_capacity, "ReShade FX source path is empty");
        return nullptr;
    }
    if (macro_definition_count && !macro_definitions) {
        copy_text(error_buffer, error_capacity, "ReShade FX macro definitions are missing");
        return nullptr;
    }

    try {
        auto effect = std::unique_ptr<MhguReshadeFx>(new (std::nothrow) MhguReshadeFx());
        if (!effect) {
            copy_text(error_buffer, error_capacity, "Out of memory creating ReShade FX effect");
            return nullptr;
        }

        effect->source_path = std::filesystem::u8path(path);
        reshadefx::preprocessor preprocessor;
        preprocessor.add_include_path(effect->source_path.parent_path());
        for (size_t i = 0; include_paths && i < include_path_count; ++i) {
            if (include_paths[i] && include_paths[i][0])
                preprocessor.add_include_path(std::filesystem::u8path(include_paths[i]));
        }

        /* ReShade 6.8.0 version encoding, Vulkan renderer family, and host GPU/
           presentation metadata. An Android application has no equivalent
           desktop executable stem, so __APPLICATION__ is the documented neutral
           value used by other ReShade FX hosts. */
        const uint32_t width = environment ? environment->buffer_width : 1;
        const uint32_t height = environment ? environment->buffer_height : 1;
        preprocessor.add_macro_definition("__RESHADE__", "60800");
        preprocessor.add_macro_definition("__VENDOR__", std::to_string(environment ? environment->vendor_id : 0));
        preprocessor.add_macro_definition("__DEVICE__", std::to_string(environment ? environment->device_id : 0));
        preprocessor.add_macro_definition("__RENDERER__", std::to_string(environment ? environment->renderer_id : 0x20000));
        preprocessor.add_macro_definition("__APPLICATION__", std::to_string(environment ? environment->application_id : 0));
        preprocessor.add_macro_definition("__RESHADE_PERFORMANCE_MODE__", "0");

        /* MHGU's captured scene depth is forward-Z: the tracked full-view clear is 1.0
           and the scene depth comparison is LESS_EQUAL. qUINT defaults this flag to 1
           (reversed-Z) when the host does not provide a preprocessor definition. */
        preprocessor.add_macro_definition("RESHADE_DEPTH_INPUT_IS_REVERSED", "0");
        diag_log_detail("[shader][reshade][detail] depth preprocessor settings reversed=0 (forward-Z) upside_down=0 logarithmic=0 far_plane=1000\n");
        preprocessor.add_macro_definition("BUFFER_WIDTH", format_number(width));
        preprocessor.add_macro_definition("BUFFER_HEIGHT", format_number(height));
        preprocessor.add_macro_definition("BUFFER_COLOR_FORMAT",
                                          std::to_string(environment ? environment->buffer_color_format : 0));
        const uint32_t bit_depth = environment ? environment->buffer_color_bit_depth : 8;
        preprocessor.add_macro_definition("BUFFER_COLOR_BIT_DEPTH", std::to_string(bit_depth));
        preprocessor.add_macro_definition("BUFFER_COLOR_DEPTH", std::to_string(bit_depth));
        preprocessor.add_macro_definition("BUFFER_COLOR_SPACE",
                                          std::to_string(environment ? environment->buffer_color_space : 0));
        preprocessor.add_macro_definition("BUFFER_RCP_WIDTH", "(1.0 / BUFFER_WIDTH)");
        preprocessor.add_macro_definition("BUFFER_RCP_HEIGHT", "(1.0 / BUFFER_HEIGHT)");

        /* Preset definitions are inserted before source preprocessing. The caller
           resolves the ReShade effect scope before root/global definitions. */
        for (size_t i = 0; i < macro_definition_count; ++i) {
            const char *name = macro_definitions[i].name;
            const char *value = macro_definitions[i].value;
            if (!name || !*name || !value) {
                copy_text(error_buffer, error_capacity, "ReShade FX macro has an empty name or value pointer");
                return nullptr;
            }
            if (!preprocessor.add_macro_definition(name, value)) {
                std::string message = "ReShade FX macro conflicts with a host or earlier definition: ";
                message += name;
                copy_text(error_buffer, error_capacity, message);
                diag_log_detail("[shader][reshade][detail] FX macro rejected source=%s name=%s reason=duplicate-or-reserved\n",
                                path, name);
                return nullptr;
            }
            diag_log_detail("[shader][reshade][detail] FX macro applied source=%s name=%s value=%s\n",
                            path, name, value);
        }

        /* Preserve the compatibility aliases used by older ReShade/GShade FX packs.
           These are the same legacy sampling aliases injected by ReShade's runtime. */
        if (!preprocessor.append_string(
                "#define tex2Doffset(s, coords, offset) tex2D(s, coords, offset)\n"
                "#define tex2Dlodoffset(s, coords, offset) tex2Dlod(s, coords, offset)\n"
                "#define tex2Dgather(s, t, c) tex2Dgather##c(s, t)\n"
                "#define tex2Dgatheroffset(s, t, o, c) tex2Dgather##c(s, t, o)\n"
                "#define tex2Dgather0 tex2DgatherR\n"
                "#define tex2Dgather1 tex2DgatherG\n"
                "#define tex2Dgather2 tex2DgatherB\n"
                "#define tex2Dgather3 tex2DgatherA\n")) {
            copy_text(error_buffer, error_capacity, preprocessor.errors());
            return nullptr;
        }

        if (!preprocessor.append_file(effect->source_path)) {
            copy_text(error_buffer, error_capacity, preprocessor.errors());
            return nullptr;
        }

        effect->backend.reset(reshadefx::create_codegen_spirv(
            true,   // Vulkan SPIR-V semantics
            false,  // no source debug information in the production runtime
            false,  // uniforms remain ordinary uniform buffers, not specialization constants
            false,  // no forced 16-bit types
            true)); // flip the fullscreen vertex Y axis for Vulkan

        if (!effect->backend) {
            copy_text(error_buffer, error_capacity, "Could not create ReShade FX SPIR-V code generator");
            return nullptr;
        }

        reshadefx::parser parser;
        const auto parse_started = std::chrono::steady_clock::now();
        if (!parser.parse(preprocessor.output(), effect->backend.get())) {
            std::string errors = preprocessor.errors() + parser.errors();
            copy_text(error_buffer, error_capacity, errors);
            diag_log_detail("[shader][reshade][detail] FX parser failed source=%s preprocessed_bytes=%zu elapsed_ms=%.2f reason=%s\n",
                            path, preprocessor.output().size(),
                            std::chrono::duration<double, std::milli>(
                                std::chrono::steady_clock::now() - compile_started).count(),
                            errors.c_str());
            return nullptr;
        }
        const auto &module = effect->backend->module();
        diag_log_detail("[shader][reshade][detail] FX parser complete source=%s preprocessed_bytes=%zu techniques=%zu textures=%zu samplers=%zu storage=%zu uniforms=%zu parse_ms=%.2f total_ms=%.2f\n",
                        path, preprocessor.output().size(), module.techniques.size(),
                        module.textures.size(), module.samplers.size(), module.storages.size(),
                        module.uniforms.size(),
                        std::chrono::duration<double, std::milli>(
                            std::chrono::steady_clock::now() - parse_started).count(),
                        std::chrono::duration<double, std::milli>(
                            std::chrono::steady_clock::now() - compile_started).count());

        if (effect->backend->module().techniques.empty()) {
            copy_text(error_buffer, error_capacity, "ReShade FX file contains no techniques");
            return nullptr;
        }

        return effect.release();
    } catch (const std::exception &exception) {
        copy_text(error_buffer, error_capacity, std::string("ReShade FX exception: ") + exception.what());
    } catch (...) {
        copy_text(error_buffer, error_capacity, "Unknown error while parsing ReShade FX effect");
    }
    return nullptr;
}

void mhgu_reshade_fx_destroy(MhguReshadeFx *effect) {
    delete effect;
}

size_t mhgu_reshade_fx_technique_count(const MhguReshadeFx *effect) {
    return effect && effect->backend ? effect->backend->module().techniques.size() : 0;
}

int mhgu_reshade_fx_get_technique(const MhguReshadeFx *effect,
                                  size_t index,
                                  MhguReshadeFxTechniqueInfo *out) {
    if (!effect || !effect->backend || !out) return 0;
    const auto &techniques = effect->backend->module().techniques;
    if (index >= techniques.size()) return 0;
    std::memset(out, 0, sizeof(*out));
    copy_text(out->name, techniques[index].name);
    out->pass_count = static_cast<uint32_t>(techniques[index].passes.size());
    return 1;
}

int mhgu_reshade_fx_get_pass(const MhguReshadeFx *effect,
                             size_t technique_index,
                             size_t pass_index,
                             MhguReshadeFxPassInfo *out) {
    if (!effect || !effect->backend || !out) return 0;
    const auto &techniques = effect->backend->module().techniques;
    if (technique_index >= techniques.size() || pass_index >= techniques[technique_index].passes.size()) return 0;
    const auto &pass = techniques[technique_index].passes[pass_index];
    std::memset(out, 0, sizeof(*out));
    copy_text(out->name, pass.name);
    copy_text(out->vertex_entry, pass.vs_entry_point);
    copy_text(out->pixel_entry, pass.ps_entry_point);
    copy_text(out->compute_entry, pass.cs_entry_point);
    for (size_t i = 0; i < MHGU_RESHADEFX_RENDER_TARGETS; ++i)
        copy_text(out->render_targets[i], pass.render_target_names[i]);
    out->viewport_width = pass.viewport_width;
    out->viewport_height = pass.viewport_height;
    out->viewport_dispatch_z = pass.viewport_dispatch_z;
    out->num_vertices = pass.num_vertices;
    bool blend_enabled = false;
    for (bool enabled : pass.blend_enable) blend_enabled = blend_enabled || enabled;
    out->flags = (pass.generate_mipmaps ? 1u : 0u) |
                 (pass.clear_render_targets ? 2u : 0u) |
                 (pass.srgb_write_enable ? 4u : 0u) |
                 (blend_enabled ? 8u : 0u) |
                 (pass.stencil_enable ? 16u : 0u);
    out->topology = static_cast<uint32_t>(pass.topology);
    for (size_t i = 0; i < MHGU_RESHADEFX_RENDER_TARGETS; ++i)
        out->render_target_write_mask[i] = pass.render_target_write_mask[i];
    out->stencil_read_mask = pass.stencil_read_mask;
    out->stencil_write_mask = pass.stencil_write_mask;
    out->stencil_reference = pass.stencil_reference_value;
    out->stencil_comparison_func = static_cast<uint32_t>(pass.stencil_comparison_func);
    out->stencil_pass_op = static_cast<uint32_t>(pass.stencil_pass_op);
    out->stencil_fail_op = static_cast<uint32_t>(pass.stencil_fail_op);
    out->stencil_depth_fail_op = static_cast<uint32_t>(pass.stencil_depth_fail_op);
    for (size_t i = 0; i < MHGU_RESHADEFX_RENDER_TARGETS; ++i) {
        out->blend_enable[i] = pass.blend_enable[i] ? 1u : 0u;
        out->source_color_blend_factor[i] = static_cast<uint32_t>(pass.source_color_blend_factor[i]);
        out->dest_color_blend_factor[i] = static_cast<uint32_t>(pass.dest_color_blend_factor[i]);
        out->color_blend_op[i] = static_cast<uint32_t>(pass.color_blend_op[i]);
        out->source_alpha_blend_factor[i] = static_cast<uint32_t>(pass.source_alpha_blend_factor[i]);
        out->dest_alpha_blend_factor[i] = static_cast<uint32_t>(pass.dest_alpha_blend_factor[i]);
        out->alpha_blend_op[i] = static_cast<uint32_t>(pass.alpha_blend_op[i]);
    }
    return 1;
}

size_t mhgu_reshade_fx_texture_count(const MhguReshadeFx *effect) {
    return effect && effect->backend ? effect->backend->module().textures.size() : 0;
}

int mhgu_reshade_fx_get_texture(const MhguReshadeFx *effect,
                                size_t index,
                                MhguReshadeFxTextureInfo *out) {
    if (!effect || !effect->backend || !out) return 0;
    const auto &textures = effect->backend->module().textures;
    if (index >= textures.size()) return 0;
    const auto &texture = textures[index];
    std::memset(out, 0, sizeof(*out));
    copy_text(out->name, texture.name);
    copy_text(out->unique_name, texture.unique_name);
    copy_text(out->semantic, texture.semantic);
    for (const auto &annotation : texture.annotations) {
        if (annotation.name.size() == 6 &&
            std::equal(annotation.name.begin(), annotation.name.end(), "source",
                [](char a, char b) {
                    return static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(a))) ==
                           static_cast<unsigned char>(b);
                })) {
            if (annotation.value.string_data.size() >= sizeof(out->source)) return 0;
            copy_text(out->source, sizeof(out->source), annotation.value.string_data);
            break;
        }
    }
    out->width = texture.width;
    out->height = texture.height;
    out->depth = texture.depth;
    out->levels = texture.levels;
    out->format = static_cast<int32_t>(texture.format);
    out->type = static_cast<int32_t>(texture.type);
    out->render_target = texture.render_target ? 1u : 0u;
    if (!out->render_target) {
        /*
         * Some ReShade effects declare an internal texture without dimensions,
         * then bind it as a pass RenderTarget. The upstream FX module exposes
         * that relationship on the pass, but such textures are not always
         * marked render_target on the texture declaration itself. Infer the
         * usage from the compiled pass outputs so these effect-owned targets
         * are allocated internally instead of being mistaken for external
         * Source textures (for example iMMERSE PredicationBuffer).
         */
        const auto &techniques = effect->backend->module().techniques;
        for (const auto &technique : techniques) {
            for (const auto &pass : technique.passes) {
                for (size_t target_index = 0;
                     target_index < MHGU_RESHADEFX_RENDER_TARGETS;
                     ++target_index) {
                    const auto &target_name = pass.render_target_names[target_index];
                    if (target_name.empty()) continue;
                    if (target_name == texture.unique_name || target_name == texture.name) {
                        out->render_target = 1u;
                        break;
                    }
                }
                if (out->render_target) break;
            }
            if (out->render_target) break;
        }
    }
    out->storage_access = texture.storage_access ? 1u : 0u;
    return 1;
}

int mhgu_reshade_fx_get_texture_usage(const MhguReshadeFx *effect,
                                      size_t texture_index,
                                      const size_t *technique_indices,
                                      size_t technique_count,
                                      uint32_t *usage_out) {
    if (usage_out) *usage_out = 0;
    if (!effect || !effect->backend || !usage_out ||
        (technique_count && !technique_indices)) return 0;
    const auto &module = effect->backend->module();
    if (texture_index >= module.textures.size()) return 0;
    const auto &texture = module.textures[texture_index];
    auto matches = [&](const std::string &name) {
        return !name.empty() && (name == texture.name || name == texture.unique_name);
    };
    if (texture.render_target) *usage_out |= MHGU_RESHADEFX_TEXTURE_DECLARED_RENDER_TARGET;
    const size_t count = technique_count;  // Zero selected techniques means no active resources.
    for (size_t selected = 0; selected < count; ++selected) {
        const size_t technique_index = technique_count ? technique_indices[selected] : selected;
        if (technique_index >= module.techniques.size()) return 0;
        const auto &technique = module.techniques[technique_index];
        for (const auto &pass : technique.passes) {
            for (const auto &target : pass.render_target_names)
                if (matches(target)) *usage_out |= MHGU_RESHADEFX_TEXTURE_USED_AS_RENDER_TARGET;
            for (const auto &binding : pass.texture_bindings)
                if (binding.index < module.samplers.size() &&
                    matches(module.samplers[binding.index].texture_name))
                    *usage_out |= MHGU_RESHADEFX_TEXTURE_USED_AS_SAMPLED;
            for (const auto &binding : pass.sampler_bindings)
                if (binding.index < module.samplers.size() &&
                    matches(module.samplers[binding.index].texture_name))
                    *usage_out |= MHGU_RESHADEFX_TEXTURE_USED_AS_SAMPLED;
            for (const auto &binding : pass.storage_bindings)
                if (binding.index < module.storages.size() &&
                    matches(module.storages[binding.index].texture_name))
                    *usage_out |= MHGU_RESHADEFX_TEXTURE_USED_AS_STORAGE;
        }
    }
    return 1;
}

size_t mhgu_reshade_fx_uniform_count(const MhguReshadeFx *effect) {
    return effect && effect->backend ? effect->backend->module().uniforms.size() : 0;
}

int mhgu_reshade_fx_get_uniform(const MhguReshadeFx *effect,
                                size_t index,
                                MhguReshadeFxUniformInfo *out) {
    if (!effect || !effect->backend || !out) return 0;
    const auto &uniforms = effect->backend->module().uniforms;
    if (index >= uniforms.size()) return 0;
    const auto &uniform = uniforms[index];
    std::memset(out, 0, sizeof(*out));
    copy_text(out->name, uniform.name);
    out->offset = uniform.offset;
    out->size = uniform.size;
    out->scalar_type = static_cast<int32_t>(uniform.type.base);
    out->rows = uniform.type.rows;
    out->columns = uniform.type.cols;
    out->annotation_count = static_cast<uint32_t>(uniform.annotations.size());
    for (const auto &annotation : uniform.annotations) {
        if (annotation.name.size() == 6 &&
            std::equal(annotation.name.begin(), annotation.name.end(), "source",
                [](char a, char b) {
                    return static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(a))) ==
                           static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(b)));
                })) {
            if (annotation.value.string_data.size() >= sizeof(out->source)) return 0;
            copy_text(out->source, sizeof(out->source), annotation.value.string_data);
            break;
        }
    }
    if (!std::strcmp(out->source, "framecount") &&
        uniform.type.rows == 1 && uniform.type.cols == 1 &&
        uniform.size == sizeof(uint32_t)) {
        switch (uniform.type.base) {
        case reshadefx::type::t_bool: out->frame_count_kind = MHGU_RESHADEFX_FRAMECOUNT_BOOL; break;
        case reshadefx::type::t_int: out->frame_count_kind = MHGU_RESHADEFX_FRAMECOUNT_INT; break;
        case reshadefx::type::t_uint: out->frame_count_kind = MHGU_RESHADEFX_FRAMECOUNT_UINT; break;
        case reshadefx::type::t_float: out->frame_count_kind = MHGU_RESHADEFX_FRAMECOUNT_FLOAT; break;
        default: out->frame_count_kind = MHGU_RESHADEFX_FRAMECOUNT_UNSUPPORTED; break;
        }
    }
    return 1;
}

size_t mhgu_reshade_fx_entry_point_count(const MhguReshadeFx *effect) {
    return effect && effect->backend ? effect->backend->module().entry_points.size() : 0;
}

int mhgu_reshade_fx_get_entry_point(const MhguReshadeFx *effect,
                                    size_t index,
                                    MhguReshadeFxEntryPointInfo *out) {
    if (!effect || !effect->backend || !out) return 0;
    const auto &entries = effect->backend->module().entry_points;
    if (index >= entries.size()) return 0;
    std::memset(out, 0, sizeof(*out));
    copy_text(out->name, entries[index].first);
    out->type = static_cast<int32_t>(entries[index].second);
    return 1;
}

int mhgu_reshade_fx_get_spirv(const MhguReshadeFx *effect,
                              const char *entry_point,
                              uint32_t *output,
                              size_t output_capacity_words,
                              size_t *required_words,
                              char *error_buffer,
                              size_t error_capacity) {
    if (required_words) *required_words = 0;
    if (error_buffer && error_capacity) error_buffer[0] = '\0';
    if (!effect || !effect->backend || !entry_point || !*entry_point) {
        copy_text(error_buffer, error_capacity, "Invalid ReShade FX effect or entry-point name");
        return -1;
    }

    std::string binary, assembly, errors;
    if (!effect->backend->assemble_code_for_entry_point(entry_point, binary, assembly, errors)) {
        copy_text(error_buffer, error_capacity, errors.empty() ? "Unknown ReShade FX shader entry point" : errors);
        diag_log_detail("[shader][reshade][detail] SPIR-V assembly failed entry=%s reason=%s\n",
                        entry_point, errors.empty() ? "Unknown ReShade FX shader entry point" : errors.c_str());
        return -1;
    }

    if (binary.size() < 5u * sizeof(uint32_t) || binary.size() % sizeof(uint32_t) != 0) {
        copy_text(error_buffer, error_capacity, "ReShade FX compiler returned an invalid SPIR-V module");
        return -1;
    }
    uint32_t magic = 0;
    std::memcpy(&magic, binary.data(), sizeof(magic));
    if (magic != 0x07230203u) {
        copy_text(error_buffer, error_capacity, "ReShade FX compiler output is not a SPIR-V module");
        diag_log_detail("[shader][reshade][detail] SPIR-V assembly rejected entry=%s magic=%#x bytes=%zu\n",
                        entry_point, magic, binary.size());
        return -1;
    }

    const size_t needed_words = binary.size() / sizeof(uint32_t);
    if (required_words) *required_words = needed_words;
    if (!output && output_capacity_words == 0) return 0;
    if (!output || output_capacity_words < needed_words) return -2;
    std::memcpy(output, binary.data(), binary.size());
    diag_log_detail("[shader][reshade][detail] SPIR-V ready entry=%s words=%zu bytes=%zu\n",
                    entry_point, needed_words, binary.size());
    return 0;
}

size_t mhgu_reshade_fx_sampler_count(const MhguReshadeFx *effect) {
    return effect && effect->backend ? effect->backend->module().samplers.size() : 0;
}

int mhgu_reshade_fx_get_sampler(const MhguReshadeFx *effect, size_t index,
                                MhguReshadeFxSamplerInfo *out) {
    if (!effect || !effect->backend || !out) return 0;
    const auto &samplers = effect->backend->module().samplers;
    if (index >= samplers.size()) return 0;
    const auto &sampler = samplers[index];
    std::memset(out, 0, sizeof(*out));
    copy_text(out->name, sampler.name);
    copy_text(out->texture_name, sampler.texture_name);
    out->filter = static_cast<int32_t>(sampler.filter);
    out->address_u = static_cast<int32_t>(sampler.address_u);
    out->address_v = static_cast<int32_t>(sampler.address_v);
    out->address_w = static_cast<int32_t>(sampler.address_w);
    out->min_lod = sampler.min_lod;
    out->max_lod = sampler.max_lod;
    out->lod_bias = sampler.lod_bias;
    out->srgb = sampler.srgb ? 1u : 0u;
    return 1;
}

size_t mhgu_reshade_fx_storage_count(const MhguReshadeFx *effect) {
    return effect && effect->backend ? effect->backend->module().storages.size() : 0;
}

int mhgu_reshade_fx_get_storage(const MhguReshadeFx *effect, size_t index,
                                MhguReshadeFxStorageInfo *out) {
    if (!effect || !effect->backend || !out) return 0;
    const auto &storages = effect->backend->module().storages;
    if (index >= storages.size()) return 0;
    const auto &storage = storages[index];
    std::memset(out, 0, sizeof(*out));
    copy_text(out->name, storage.name);
    copy_text(out->texture_name, storage.texture_name);
    out->level = storage.level;
    out->type = static_cast<int32_t>(storage.type.base);
    return 1;
}

static bool get_pass_bindings(const MhguReshadeFx *effect, size_t technique_index, size_t pass_index,
                              int kind, const std::vector<reshadefx::texture_binding> **textures,
                              const std::vector<reshadefx::sampler_binding> **samplers,
                              const std::vector<reshadefx::storage_binding> **storages) {
    if (!effect || !effect->backend) return false;
    const auto &techniques = effect->backend->module().techniques;
    if (technique_index >= techniques.size() || pass_index >= techniques[technique_index].passes.size()) return false;
    const auto &pass = techniques[technique_index].passes[pass_index];
    if (kind == 0 && textures) *textures = &pass.texture_bindings;
    else if (kind == 1 && samplers) *samplers = &pass.sampler_bindings;
    else if (kind == 2 && storages) *storages = &pass.storage_bindings;
    else return false;
    return true;
}

size_t mhgu_reshade_fx_pass_texture_binding_count(const MhguReshadeFx *effect,
                                                   size_t technique_index, size_t pass_index) {
    const std::vector<reshadefx::texture_binding> *bindings = nullptr;
    return get_pass_bindings(effect, technique_index, pass_index, 0, &bindings, nullptr, nullptr) ? bindings->size() : 0;
}

int mhgu_reshade_fx_get_pass_texture_binding(const MhguReshadeFx *effect,
                                              size_t technique_index, size_t pass_index,
                                              size_t binding_index, MhguReshadeFxBindingInfo *out) {
    const std::vector<reshadefx::texture_binding> *bindings = nullptr;
    if (!out || !get_pass_bindings(effect, technique_index, pass_index, 0, &bindings, nullptr, nullptr) ||
        binding_index >= bindings->size()) return 0;
    out->binding = (*bindings)[binding_index].entry_point_binding;
    out->index = static_cast<uint32_t>((*bindings)[binding_index].index);
    return 1;
}

size_t mhgu_reshade_fx_pass_sampler_binding_count(const MhguReshadeFx *effect,
                                                   size_t technique_index, size_t pass_index) {
    const std::vector<reshadefx::sampler_binding> *bindings = nullptr;
    return get_pass_bindings(effect, technique_index, pass_index, 1, nullptr, &bindings, nullptr) ? bindings->size() : 0;
}

int mhgu_reshade_fx_get_pass_sampler_binding(const MhguReshadeFx *effect,
                                              size_t technique_index, size_t pass_index,
                                              size_t binding_index, MhguReshadeFxBindingInfo *out) {
    const std::vector<reshadefx::sampler_binding> *bindings = nullptr;
    if (!out || !get_pass_bindings(effect, technique_index, pass_index, 1, nullptr, &bindings, nullptr) ||
        binding_index >= bindings->size()) return 0;
    out->binding = (*bindings)[binding_index].entry_point_binding;
    out->index = static_cast<uint32_t>((*bindings)[binding_index].index);
    return 1;
}

size_t mhgu_reshade_fx_pass_storage_binding_count(const MhguReshadeFx *effect,
                                                   size_t technique_index, size_t pass_index) {
    const std::vector<reshadefx::storage_binding> *bindings = nullptr;
    return get_pass_bindings(effect, technique_index, pass_index, 2, nullptr, nullptr, &bindings) ? bindings->size() : 0;
}

int mhgu_reshade_fx_get_pass_storage_binding(const MhguReshadeFx *effect,
                                              size_t technique_index, size_t pass_index,
                                              size_t binding_index, MhguReshadeFxBindingInfo *out) {
    const std::vector<reshadefx::storage_binding> *bindings = nullptr;
    if (!out || !get_pass_bindings(effect, technique_index, pass_index, 2, nullptr, nullptr, &bindings) ||
        binding_index >= bindings->size()) return 0;
    out->binding = (*bindings)[binding_index].entry_point_binding;
    out->index = static_cast<uint32_t>((*bindings)[binding_index].index);
    return 1;
}

int mhgu_reshade_fx_copy_uniform_storage(const MhguReshadeFx *effect,
                                         void *output, size_t output_capacity,
                                         size_t *required_capacity) {
    if (required_capacity) *required_capacity = 0;
    if (!effect || !effect->backend) return -1;

    const auto &module = effect->backend->module();
    const size_t required = module.total_uniform_size;
    if (required_capacity) *required_capacity = required;
    if (!output && output_capacity == 0) return 0;
    if (!output || output_capacity < required) return -2;
    auto *bytes = static_cast<uint8_t *>(output);
    if (required) std::memset(bytes, 0, required);

    for (const auto &uniform : module.uniforms) {
        if (!uniform.has_initializer_value || uniform.offset >= required) continue;
        const auto &type = uniform.type;
        const uint32_t rows = type.rows ? type.rows : 1;
        const uint32_t columns = type.cols ? type.cols : 1;
        const bool matrix = columns > 1;
        const bool array = type.is_array();
        const uint32_t array_count = array ? type.array_length : 1;
        // Unsized uniform arrays cannot be represented safely by this fixed-size host block.
        if (array && (array_count == 0 || array_count == UINT32_MAX)) return -1;
        const size_t element_bytes = matrix ? static_cast<size_t>(rows) * 16u
                                            : static_cast<size_t>(rows) * 4u;
        const size_t stride = array ? ((element_bytes + 15u) & ~size_t(15u)) : element_bytes;
        const uint32_t components = rows * columns;
        const size_t uniform_end = std::min(required, static_cast<size_t>(uniform.offset) + uniform.size);

        for (uint32_t a = 0; a < array_count; ++a) {
            const reshadefx::constant *value = &uniform.initializer_value;
            if (array) {
                if (a >= uniform.initializer_value.array_data.size()) break;
                value = &uniform.initializer_value.array_data[a];
            }
            for (uint32_t c = 0; c < components; ++c) {
                const size_t component_offset = matrix
                    ? static_cast<size_t>(c / rows) * 16u + static_cast<size_t>(c % rows) * 4u
                    : static_cast<size_t>(c) * 4u;
                const size_t dst = static_cast<size_t>(uniform.offset) + static_cast<size_t>(a) * stride + component_offset;
                if (dst > uniform_end || uniform_end - dst < 4u) return -1;
                switch (type.base) {
                case reshadefx::type::t_bool:
                case reshadefx::type::t_int:
                case reshadefx::type::t_min16int:
                    std::memcpy(bytes + dst, &value->as_int[c], 4);
                    break;
                case reshadefx::type::t_uint:
                case reshadefx::type::t_min16uint:
                    std::memcpy(bytes + dst, &value->as_uint[c], 4);
                    break;
                case reshadefx::type::t_float:
                case reshadefx::type::t_min16float:
                    std::memcpy(bytes + dst, &value->as_float[c], 4);
                    break;
                default:
                    // Unsupported scalar types remain zero-initialized.
                    break;
                }
            }
        }
    }
    return 0;
}

int mhgu_reshade_fx_apply_uniform_value(const MhguReshadeFx *effect,
                                        const char *uniform_name,
                                        const char *value,
                                        void *uniform_storage,
                                        size_t storage_capacity) {
    try {
    if (!effect || !effect->backend || !uniform_name || !*uniform_name ||
        !value || !uniform_storage)
        return -1;

    const auto &module = effect->backend->module();
    const auto it = std::find_if(module.uniforms.begin(), module.uniforms.end(),
        [&](const reshadefx::uniform &uniform) {
            if (uniform.name.size() != std::strlen(uniform_name)) return false;
            return std::equal(uniform.name.begin(), uniform.name.end(), uniform_name,
                [](char a, char b) {
                    return static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(a))) ==
                           static_cast<unsigned char>(std::tolower(static_cast<unsigned char>(b)));
                });
        });
    if (it == module.uniforms.end()) return 1;

    const auto &uniform = *it;
    const auto &type = uniform.type;
    if (!type.is_numeric()) return 1;

    const uint32_t rows = type.rows ? type.rows : 1;
    const uint32_t columns = type.cols ? type.cols : 1;
    const bool matrix = columns > 1;
    const bool array = type.is_array();
    const uint32_t array_count = array ? type.array_length : 1;
    if (!rows || !columns || (array && (array_count == 0 || array_count == UINT32_MAX)))
        return -1;

    const uint64_t components_per_element = static_cast<uint64_t>(rows) * columns;
    const uint64_t required_values = components_per_element * array_count;
    if (!required_values || required_values > 4096) return -1;

    std::vector<double> parsed;
    parsed.reserve(static_cast<size_t>(required_values));
    const char *cursor = value;
    while (*cursor) {
        while (std::isspace(static_cast<unsigned char>(*cursor))) ++cursor;
        if (!*cursor) break;
        if (parsed.size() >= required_values) return -1;

        errno = 0;
        char *end = nullptr;
        double number = std::strtod(cursor, &end);
        if (end == cursor) {
            const char *token_end = std::strchr(cursor, ',');
            if (!token_end) token_end = cursor + std::strlen(cursor);
            std::string token(cursor, static_cast<size_t>(token_end - cursor));
            token.erase(0, token.find_first_not_of(" \t\r\n"));
            const size_t last = token.find_last_not_of(" \t\r\n");
            if (last == std::string::npos) return -1;
            token.resize(last + 1);
            std::transform(token.begin(), token.end(), token.begin(),
                           [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
            if (type.base != reshadefx::type::t_bool) return -1;
            if (token == "true" || token == "on" || token == "yes" || token == "enabled")
                number = 1.0;
            else if (token == "false" || token == "off" || token == "no" || token == "disabled")
                number = 0.0;
            else
                return -1;
            end = const_cast<char *>(token_end);
        } else if (errno == ERANGE || !std::isfinite(number)) {
            return -1;
        }
        parsed.push_back(number);
        cursor = end;

        while (std::isspace(static_cast<unsigned char>(*cursor))) ++cursor;
        if (!*cursor) break;
        if (*cursor != ',') return -1;
        ++cursor;
    }
    if (parsed.size() != required_values) return -1;

    const size_t element_bytes = matrix ? static_cast<size_t>(rows) * 16u
                                        : static_cast<size_t>(rows) * 4u;
    const size_t stride = array ? ((element_bytes + 15u) & ~size_t(15u)) : element_bytes;
    if (uniform.offset > storage_capacity ||
        uniform.size > storage_capacity - uniform.offset)
        return -1;
    const size_t uniform_end = static_cast<size_t>(uniform.offset) + uniform.size;
    auto *bytes = static_cast<uint8_t *>(uniform_storage);

    for (uint32_t a = 0; a < array_count; ++a) {
        for (uint32_t c = 0; c < components_per_element; ++c) {
            const size_t component_offset = matrix
                ? static_cast<size_t>(c / rows) * 16u + static_cast<size_t>(c % rows) * 4u
                : static_cast<size_t>(c) * 4u;
            const size_t dst = static_cast<size_t>(uniform.offset) +
                               static_cast<size_t>(a) * stride + component_offset;
            if (dst > uniform_end || uniform_end - dst < 4u ||
                dst > storage_capacity || storage_capacity - dst < 4u)
                return -1;

            const double number = parsed[static_cast<size_t>(a) * components_per_element + c];
            switch (type.base) {
            case reshadefx::type::t_bool: {
                const int32_t result = number != 0.0 ? 1 : 0;
                std::memcpy(bytes + dst, &result, sizeof result);
                break;
            }
            case reshadefx::type::t_int:
            case reshadefx::type::t_min16int: {
                if (std::trunc(number) != number ||
                    number < static_cast<double>(INT32_MIN) ||
                    number > static_cast<double>(INT32_MAX)) return -1;
                const int32_t result = static_cast<int32_t>(number);
                std::memcpy(bytes + dst, &result, sizeof result);
                break;
            }
            case reshadefx::type::t_uint:
            case reshadefx::type::t_min16uint: {
                if (std::trunc(number) != number ||
                    number < 0.0 || number > static_cast<double>(UINT32_MAX)) return -1;
                const uint32_t result = static_cast<uint32_t>(number);
                std::memcpy(bytes + dst, &result, sizeof result);
                break;
            }
            case reshadefx::type::t_float:
            case reshadefx::type::t_min16float: {
                if (number < -static_cast<double>(std::numeric_limits<float>::max()) ||
                    number > static_cast<double>(std::numeric_limits<float>::max())) return -1;
                const float result = static_cast<float>(number);
                std::memcpy(bytes + dst, &result, sizeof result);
                break;
            }
            default:
                return 1;
            }
        }
    }
    return 0;
    } catch (...) {
        return -1;
    }
}

} // extern "C"
