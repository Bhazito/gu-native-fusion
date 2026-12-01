#include "reshade_fx.h"

#include <algorithm>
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
                                            uint32_t buffer_width,
                                            uint32_t buffer_height,
                                            const char *const *include_paths,
                                            size_t include_path_count,
                                            char *error_buffer,
                                            size_t error_capacity) {
    if (error_buffer && error_capacity) error_buffer[0] = '\0';
    if (!path || !*path) {
        copy_text(error_buffer, error_capacity, "ReShade FX source path is empty");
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

        // Match the standard ReShade FX preprocessor environment. Width/height
        // are the current presentation dimensions supplied by the host.
        // ReShade 6.8.0's version encoding and the standard fxc preprocessor mode.
        preprocessor.add_macro_definition("__RESHADE__", "60800");
        preprocessor.add_macro_definition("__RESHADE_PERFORMANCE_MODE__", "0");
        preprocessor.add_macro_definition("BUFFER_WIDTH", format_number(buffer_width));
        preprocessor.add_macro_definition("BUFFER_HEIGHT", format_number(buffer_height));
        preprocessor.add_macro_definition("BUFFER_RCP_WIDTH", "(1.0 / BUFFER_WIDTH)");
        preprocessor.add_macro_definition("BUFFER_RCP_HEIGHT", "(1.0 / BUFFER_HEIGHT)");

        if (!preprocessor.append_file(effect->source_path)) {
            copy_text(error_buffer, error_capacity, preprocessor.errors());
            return nullptr;
        }

        effect->backend.reset(reshadefx::create_codegen_glsl(
            true,   // Vulkan GLSL semantics
            false,  // no source debug information in the production runtime
            false,  // uniforms remain ordinary uniform buffers, not specialization constants
            false,  // no forced 16-bit types
            true)); // flip the fullscreen vertex Y axis for Vulkan

        if (!effect->backend) {
            copy_text(error_buffer, error_capacity, "Could not create ReShade FX GLSL code generator");
            return nullptr;
        }

        reshadefx::parser parser;
        if (!parser.parse(preprocessor.output(), effect->backend.get())) {
            std::string errors = preprocessor.errors() + parser.errors();
            copy_text(error_buffer, error_capacity, errors);
            return nullptr;
        }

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
    out->flags = (pass.generate_mipmaps ? 1u : 0u) |
                 (pass.clear_render_targets ? 2u : 0u) |
                 (pass.srgb_write_enable ? 4u : 0u);
    out->topology = static_cast<uint32_t>(pass.topology);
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
    copy_text(out->semantic, texture.semantic);
    out->width = texture.width;
    out->height = texture.height;
    out->depth = texture.depth;
    out->levels = texture.levels;
    out->format = static_cast<int32_t>(texture.format);
    out->type = static_cast<int32_t>(texture.type);
    out->render_target = texture.render_target ? 1u : 0u;
    out->storage_access = texture.storage_access ? 1u : 0u;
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

int mhgu_reshade_fx_get_glsl(const MhguReshadeFx *effect,
                             const char *entry_point,
                             char *output,
                             size_t output_capacity,
                             size_t *required_capacity,
                             char *error_buffer,
                             size_t error_capacity) {
    if (required_capacity) *required_capacity = 0;
    if (error_buffer && error_capacity) error_buffer[0] = '\0';
    if (!effect || !effect->backend || !entry_point || !*entry_point) {
        copy_text(error_buffer, error_capacity, "Invalid ReShade FX effect or entry-point name");
        return -1;
    }

    std::string code, assembly, errors;
    if (!effect->backend->assemble_code_for_entry_point(entry_point, code, assembly, errors)) {
        copy_text(error_buffer, error_capacity, errors.empty() ? "Unknown ReShade FX shader entry point" : errors);
        return -1;
    }

    const size_t needed = code.size() + 1;
    if (required_capacity) *required_capacity = needed;
    if (!output && output_capacity == 0) return 0;
    if (!output || output_capacity < needed) return -2;
    std::memcpy(output, code.data(), code.size());
    output[code.size()] = '\0';
    return 0;
}

} // extern "C"
