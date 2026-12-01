#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace mhgu {
namespace reshade {

struct ShaderLibraryAsset {
    std::string path;
    std::string package;
    std::string source_archive;
    std::string kind;
    std::uintmax_t size = 0;
};

struct ShaderLibraryEffect {
    std::filesystem::path source_path;
    std::string path;
    std::string package;
    std::string source_archive;
    std::string version;
    std::vector<std::string> techniques;
    std::vector<std::string> includes;
    std::vector<std::string> textures;
    std::vector<std::string> missing_dependencies;
    std::vector<std::string> optional_missing_dependencies;
    bool needs_depth = false;
    bool declares_compute = false;
    bool declares_stencil = false;
    bool declares_blend = false;
    bool declares_srgb_write = false;
    bool declares_mrt = false;
};

struct ShaderLibraryManifest {
    std::vector<ShaderLibraryEffect> effects;
    std::vector<ShaderLibraryAsset> assets;
    size_t duplicate_effect_filename_groups = 0;
    size_t duplicate_asset_filename_groups = 0;
    size_t duplicate_technique_groups = 0;
    size_t missing_dependency_count = 0;
    size_t optional_missing_dependency_count = 0;
    size_t depth_effect_count = 0;
    size_t compute_effect_count = 0;
    size_t stencil_effect_count = 0;
    size_t blend_effect_count = 0;
    size_t srgb_effect_count = 0;
    size_t mrt_effect_count = 0;
};

// Scans user-installed ReShade files without compiling effects. Package roots are kept
// isolated so identically named includes or textures from unrelated packs never cross-resolve.
bool scan_shader_library(const std::filesystem::path &shader_root,
                         ShaderLibraryManifest &out,
                         std::string &error);

// Writes the complete FX/include/texture inventory as an atomically replaced JSON file.
bool write_shader_library_manifest(const std::filesystem::path &manifest_path,
                                   const ShaderLibraryManifest &manifest,
                                   std::string &error);

} // namespace reshade
} // namespace mhgu
