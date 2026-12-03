#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace mhgu {
namespace reshade {

struct PresetParameter {
    std::string section;
    std::string name;
    std::string value;
};

struct PresetPreprocessorDefinition {
    std::string section; // empty = preset root; otherwise effect filename
    std::string name;
    std::string value;
};

struct PresetTechnique {
    std::string name;          // INI identifier, optionally TechniqueName@Effect.fx or a package-relative .fx path
    std::string runtime_name;  // bare technique name used by the FX compiler
    std::string effect_file;
    std::filesystem::path source_path; // resolved .fx path used by the runtime; effect_file remains the UI-friendly leaf name
    std::string status;       // AVAILABLE, MISSING, or UNSUPPORTED
    std::string diagnostic;
    bool enabled = false;
};

struct PresetInfo {
    std::string name;
    std::filesystem::path source_path;
    std::vector<std::string> effect_search_paths;
    std::vector<std::string> texture_search_paths;
    std::vector<std::string> technique_sorting;
    std::vector<PresetTechnique> techniques;
    std::vector<PresetParameter> parameters;
    std::vector<PresetPreprocessorDefinition> preprocessor_definitions;
    size_t source_effect_count = 0;
    size_t missing_technique_count = 0;
    size_t unsupported_technique_count = 0;
};

// Parses the ReShade INI, resolves effect search paths, maps configured techniques to
// .fx files, verifies .fxh and external texture dependencies, and validates each effect
// through the vendored ReShade FX compiler.
bool load_preset(const std::filesystem::path &preset_path,
                 const std::filesystem::path &shader_root,
                 PresetInfo &out,
                 std::string &error);

// Updates one [TECHNIQUES] boolean while preserving other preset entries.
bool set_technique_enabled(const std::filesystem::path &preset_path,
                           const std::string &technique,
                           bool enabled,
                           std::string &error);

} // namespace reshade
} // namespace mhgu
