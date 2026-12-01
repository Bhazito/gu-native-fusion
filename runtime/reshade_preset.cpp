#include "reshade_preset.h"
#include "reshade_preset_runtime.h"

#include "reshade_fx.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstddef>
#include <exception>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <system_error>

namespace mhgu {
namespace reshade {
namespace {

constexpr size_t MAX_PRESET_BYTES = 4u * 1024u * 1024u;
constexpr size_t MAX_EFFECT_BYTES = 8u * 1024u * 1024u;
constexpr size_t MAX_EFFECT_FILES = 256;
constexpr size_t MAX_TECHNIQUES = 2048;
constexpr size_t MAX_INI_ITEMS = 8192;
constexpr size_t MAX_SEARCH_DEPTH = 7;

struct IniItem {
    std::string section;
    std::string key;
    std::string value;
};

struct EffectRecord {
    std::filesystem::path path;
    std::vector<std::string> techniques;
    std::string compile_error;
    std::string missing_dependency;
    bool compiled = false;
};

std::string trim(std::string value) {
    const size_t first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const size_t last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

bool read_text(const std::filesystem::path &path, size_t limit, std::string &out, std::string &error) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);
    if (ec) {
        error = "cannot stat " + path.string() + ": " + ec.message();
        return false;
    }
    if (size == 0 || size > limit) {
        error = size == 0 ? "file is empty: " + path.string() : "file exceeds size limit: " + path.string();
        return false;
    }
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        error = "cannot open " + path.string();
        return false;
    }
    out.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    if (out.size() != size) {
        error = "short read from " + path.string();
        return false;
    }
    return true;
}

bool parse_ini(const std::string &text, std::vector<IniItem> &items, std::string &error) {
    std::istringstream input(text);
    std::string line, section;
    size_t line_number = 0;
    while (std::getline(input, line)) {
        ++line_number;
        if (line_number == 1 && line.size() >= 3 &&
            static_cast<unsigned char>(line[0]) == 0xEF &&
            static_cast<unsigned char>(line[1]) == 0xBB &&
            static_cast<unsigned char>(line[2]) == 0xBF)
            line.erase(0, 3);
        line = trim(line);
        if (line.empty() || line[0] == ';' || line[0] == '#') continue;
        if (line.front() == '[' && line.back() == ']') {
            section = trim(line.substr(1, line.size() - 2));
            continue;
        }
        const size_t equal = line.find('=');
        if (equal == std::string::npos) continue;
        std::string key = trim(line.substr(0, equal));
        std::string value = trim(line.substr(equal + 1));
        // Semicolons also delimit ReShade search paths, so only strip an inline
        // comment when it is separated from the value by whitespace.
        size_t comment = std::string::npos;
        for (size_t i = 1; i < value.size(); ++i) {
            if ((value[i] == ';' || value[i] == '#') &&
                std::isspace(static_cast<unsigned char>(value[i - 1]))) {
                comment = i;
                break;
            }
        }
        if (comment != std::string::npos) value = trim(value.substr(0, comment));
        if (key.empty()) continue;
        if (items.size() >= MAX_INI_ITEMS) {
            error = "preset contains too many INI entries";
            return false;
        }
        items.push_back({section, key, value});
    }
    if (items.empty()) {
        error = "preset has no readable key/value entries";
        return false;
    }
    return true;
}

bool ini_bool(const std::string &value) {
    const std::string v = lower(trim(value));
    return v == "1" || v == "true" || v == "on" || v == "yes" || v == "enabled";
}

std::vector<std::string> split_paths(const std::string &value) {
    std::vector<std::string> result;
    std::string part;
    for (char c : value) {
        if (c == ';' || c == '|') {
            part = trim(part);
            if (!part.empty()) result.push_back(part);
            part.clear();
        } else {
            part.push_back(c);
        }
    }
    part = trim(part);
    if (!part.empty()) result.push_back(part);
    return result;
}

std::vector<std::string> split_sorting(const std::string &value) {
    std::vector<std::string> result;
    std::string part;
    for (char c : value) {
        if (c == ',' || c == ';' || c == '|') {
            part = trim(part);
            if (!part.empty()) result.push_back(part);
            part.clear();
        } else {
            part.push_back(c);
        }
    }
    part = trim(part);
    if (!part.empty()) result.push_back(part);
    return result;
}

bool is_absolute_any(const std::filesystem::path &path) {
    if (path.is_absolute()) return true;
    const std::string s = path.string();
    return s.size() > 2 && std::isalpha(static_cast<unsigned char>(s[0])) && s[1] == ':';
}

std::filesystem::path normalise_path(std::string value) {
    std::replace(value.begin(), value.end(), '\\', '/');
    while (value.rfind("./", 0) == 0) value.erase(0, 2);
    return std::filesystem::u8path(value).lexically_normal();
}

void add_unique_path(std::vector<std::filesystem::path> &paths, const std::filesystem::path &path) {
    if (path.empty()) return;
    std::error_code ec;
    auto candidate = std::filesystem::absolute(path, ec);
    if (ec) candidate = path;
    candidate = candidate.lexically_normal();
    for (const auto &existing : paths)
        if (existing.generic_string() == candidate.generic_string()) return;
    paths.push_back(std::move(candidate));
}

std::vector<std::filesystem::path> build_search_roots(
    const std::filesystem::path &preset_path,
    const std::filesystem::path &shader_root,
    const std::vector<std::string> &configured) {
    std::vector<std::filesystem::path> roots;
    add_unique_path(roots, preset_path.parent_path());
    add_unique_path(roots, shader_root);
    for (const auto &item : configured) {
        std::string value = item;
        std::replace(value.begin(), value.end(), '\\', '/');
        const bool recursive = value.find("**") != std::string::npos;
        const size_t wildcard = value.find('*');
        if (wildcard != std::string::npos) value.resize(wildcard);
        while (!value.empty() && (value.back() == '/' || value.back() == '\\')) value.pop_back();
        std::filesystem::path relative = normalise_path(value);
        if (relative.empty()) continue;
        if (is_absolute_any(relative)) {
            add_unique_path(roots, relative);
        } else {
            add_unique_path(roots, preset_path.parent_path() / relative);
            add_unique_path(roots, shader_root / relative);
            add_unique_path(roots, shader_root.parent_path() / relative);
        }
        (void)recursive; // all roots are walked recursively with a bounded depth below
    }
    return roots;
}

bool has_extension(const std::filesystem::path &path, const char *extension) {
    return lower(path.extension().string()) == extension;
}

void enumerate_fx_files(const std::vector<std::filesystem::path> &roots,
                        std::vector<std::filesystem::path> &files) {
    std::set<std::string> seen;
    for (const auto &root : roots) {
        std::error_code ec;
        if (!std::filesystem::is_directory(root, ec) || ec) continue;
        std::filesystem::recursive_directory_iterator it(
            root, std::filesystem::directory_options::skip_permission_denied, ec), end;
        while (!ec && it != end && files.size() < MAX_EFFECT_FILES) {
            const auto depth = it.depth();
            if (depth > static_cast<int>(MAX_SEARCH_DEPTH)) {
                it.disable_recursion_pending();
                it.increment(ec);
                continue;
            }
            std::error_code file_ec;
            if (it->is_regular_file(file_ec) && !file_ec && has_extension(it->path(), ".fx")) {
                const std::string key = lower(it->path().lexically_normal().generic_string());
                if (seen.insert(key).second) files.push_back(it->path());
            }
            it.increment(ec);
        }
    }
}

bool resolve_dependency(const std::filesystem::path &effect_file,
                        const std::string &dependency,
                        const std::vector<std::filesystem::path> &roots) {
    if (dependency.empty()) return true;
    const auto relative = normalise_path(dependency);
    if (is_absolute_any(relative)) {
        std::error_code ec;
        return std::filesystem::is_regular_file(relative, ec) && !ec;
    }
    std::vector<std::filesystem::path> candidates;
    add_unique_path(candidates, effect_file.parent_path() / relative);
    for (const auto &root : roots) add_unique_path(candidates, root / relative);
    for (const auto &candidate : candidates) {
        std::error_code ec;
        if (std::filesystem::is_regular_file(candidate, ec) && !ec) return true;
    }
    return false;
}

std::string missing_dependencies(const std::filesystem::path &effect_file,
                                 const std::vector<std::filesystem::path> &effect_roots,
                                 const std::vector<std::filesystem::path> &texture_roots) {
    std::string source, error;
    if (!read_text(effect_file, MAX_EFFECT_BYTES, source, error)) return error;
    std::istringstream lines(source);
    std::string line;
    while (std::getline(lines, line)) {
        const std::string folded = lower(line);
        const size_t include = folded.find("#include");
        if (include != std::string::npos) {
            const size_t first = line.find_first_of("\"<", include + 8);
            if (first != std::string::npos) {
                const char close = line[first] == '<' ? '>' : '"';
                const size_t last = line.find(close, first + 1);
                if (last != std::string::npos) {
                    const std::string dep = trim(line.substr(first + 1, last - first - 1));
                    if (!resolve_dependency(effect_file, dep, effect_roots))
                        return "missing include: " + dep;
                }
            }
        }
        // ReShade texture declarations normally reference external images by quoted filename.
        for (size_t pos = 0; (pos = line.find('"', pos)) != std::string::npos;) {
            const size_t end = line.find('"', pos + 1);
            if (end == std::string::npos) break;
            const std::string value = trim(line.substr(pos + 1, end - pos - 1));
            const std::string ext = lower(std::filesystem::u8path(value).extension().string());
            if (ext == ".png" || ext == ".dds" || ext == ".jpg" || ext == ".jpeg" ||
                ext == ".bmp" || ext == ".tga" || ext == ".hdr" || ext == ".tif" || ext == ".tiff") {
                if (!resolve_dependency(effect_file, value, texture_roots) &&
                    !resolve_dependency(effect_file, value, effect_roots))
                    return "missing texture: " + value;
            }
            pos = end + 1;
        }
    }
    return {};
}

std::string compile_effect(const std::filesystem::path &path,
                           const std::vector<std::filesystem::path> &include_roots,
                           std::vector<std::string> &techniques) {
    char diagnostic[4096] = {};
    std::vector<std::string> include_path_strings;
    std::vector<const char *> include_path_ptrs;
    include_path_strings.reserve(include_roots.size());
    include_path_ptrs.reserve(include_roots.size());
    for (const auto &root : include_roots)
        include_path_strings.push_back(root.string());
    for (const auto &root : include_path_strings)
        include_path_ptrs.push_back(root.c_str());
    MhguReshadeFx *effect = mhgu_reshade_fx_compile_file(path.string().c_str(), 1280, 720,
                                                         include_path_ptrs.data(), include_path_ptrs.size(),
                                                         diagnostic, sizeof diagnostic);
    if (!effect) return diagnostic[0] ? diagnostic : "ReShade FX compiler rejected this effect";
    const size_t count = mhgu_reshade_fx_technique_count(effect);
    for (size_t i = 0; i < count; ++i) {
        MhguReshadeFxTechniqueInfo info = {};
        if (mhgu_reshade_fx_get_technique(effect, i, &info) && info.name[0])
            techniques.emplace_back(info.name);
    }
    mhgu_reshade_fx_destroy(effect);
    return techniques.empty() ? "effect contains no usable techniques" : std::string();
}

std::string lookup_source(const std::string &technique,
                          const std::map<std::string, size_t> &technique_sources,
                          const std::vector<EffectRecord> &effects) {
    const auto it = technique_sources.find(lower(technique));
    return it == technique_sources.end() ? std::string() : effects[it->second].path.filename().string();
}

bool write_atomic(const std::filesystem::path &path, const std::string &content, std::string &error) {
    auto temp = path;
    temp += ".tmp";
    {
        std::ofstream file(temp, std::ios::binary | std::ios::trunc);
        if (!file) {
            error = "cannot write temporary preset: " + temp.string();
            return false;
        }
        file.write(content.data(), static_cast<std::streamsize>(content.size()));
        file.flush();
        if (!file) {
            error = "failed writing temporary preset: " + temp.string();
            file.close();
            std::error_code remove_ec;
            std::filesystem::remove(temp, remove_ec);
            return false;
        }
    }
    std::error_code ec;
    std::filesystem::rename(temp, path, ec);
    if (!ec) return true;
    // Windows does not replace an existing file with rename; keep a recoverable backup.
    auto backup = path;
    backup += ".previous";
    std::error_code backup_ec;
    std::filesystem::remove(backup, backup_ec);
    backup_ec.clear();
    const bool had_original = std::filesystem::exists(path, backup_ec) && !backup_ec;
    if (had_original) {
        std::filesystem::rename(path, backup, backup_ec);
        if (backup_ec) {
            std::filesystem::remove(temp, ec);
            error = "cannot back up the existing preset: " + backup_ec.message();
            return false;
        }
    }
    ec.clear();
    std::filesystem::rename(temp, path, ec);
    if (ec) {
        if (had_original) {
            std::error_code restore_ec;
            std::filesystem::rename(backup, path, restore_ec);
        }
        std::filesystem::remove(temp, backup_ec);
        error = "cannot replace preset: " + ec.message();
        return false;
    }
    std::filesystem::remove(backup, backup_ec);
    return true;
}

} // namespace

bool load_preset(const std::filesystem::path &preset_path,
                 const std::filesystem::path &shader_root,
                 PresetInfo &out,
                 std::string &error) {
    out = {};
    error.clear();
    std::string text;
    if (!read_text(preset_path, MAX_PRESET_BYTES, text, error)) return false;

    std::vector<IniItem> items;
    if (!parse_ini(text, items, error)) return false;
    out.name = preset_path.stem().string();
    out.source_path = preset_path;

    std::map<std::string, bool> enabled;
    std::vector<std::string> technique_names;
    std::string explicit_sorting;
    for (const auto &item : items) {
        const std::string section = lower(item.section);
        const std::string key = lower(item.key);
        if (key == "effectsearchpaths") {
            auto paths = split_paths(item.value);
            out.effect_search_paths.insert(out.effect_search_paths.end(), paths.begin(), paths.end());
        } else if (key == "texturesearchpaths") {
            auto paths = split_paths(item.value);
            out.texture_search_paths.insert(out.texture_search_paths.end(), paths.begin(), paths.end());
        } else if (key == "techniquesorting") {
            // Older ReShade presets place Techniques/TechniqueSorting at the INI root;
            // newer presets may put them under [TECHNIQUES].
            explicit_sorting = item.value;
        } else if (key == "techniques" && section != "techniques") {
            // Legacy format: Techniques is a comma-separated list of enabled
            // TechniqueName@Effect.fx identifiers, not one boolean per line.
            for (const auto &name : split_sorting(item.value)) {
                const std::string canonical = lower(name);
                if (!enabled.count(canonical)) technique_names.push_back(name);
                enabled[canonical] = true;
            }
        } else if (section == "techniques") {
            const std::string canonical = lower(item.key);
            if (!enabled.count(canonical)) technique_names.push_back(item.key);
            enabled[canonical] = ini_bool(item.value);
        } else {
            // Retain every other preset/effect setting (including GENERAL, VARIABLES,
            // INPUT, hotkeys, and per-effect parameter sections) instead of discarding fields.
            out.parameters.push_back({item.section, item.key, item.value});
        }
    }

    out.technique_sorting = split_sorting(explicit_sorting);
    if (!out.technique_sorting.empty()) {
        std::vector<std::string> ordered;
        std::set<std::string> used;
        for (const auto &name : out.technique_sorting) {
            const std::string key = lower(name);
            // TechniqueSorting is the complete selectable list in classic presets;
            // enabled[] contains only the active list from the root Techniques key.
            if (used.insert(key).second) ordered.push_back(name);
        }
        for (const auto &name : technique_names)
            if (used.insert(lower(name)).second) ordered.push_back(name);
        technique_names.swap(ordered);
    } else {
        out.technique_sorting = technique_names;
    }
    if (technique_names.size() > MAX_TECHNIQUES) {
        error = "preset has too many techniques";
        return false;
    }

    const auto effect_roots = build_search_roots(preset_path, shader_root, out.effect_search_paths);
    const auto texture_roots = build_search_roots(preset_path, shader_root, out.texture_search_paths);
    std::vector<std::filesystem::path> effect_files;
    enumerate_fx_files(effect_roots, effect_files);
    out.source_effect_count = effect_files.size();

    std::vector<EffectRecord> effects;
    effects.reserve(effect_files.size());
    std::map<std::string, size_t> technique_sources;
    for (const auto &path : effect_files) {
        EffectRecord record;
        record.path = path;
        record.missing_dependency = missing_dependencies(path, effect_roots, texture_roots);
        record.compile_error = compile_effect(path, effect_roots, record.techniques);
        record.compiled = record.compile_error.empty();
        const size_t index = effects.size();
        const std::string effect_filename = path.filename().string();
        for (const auto &name : record.techniques) {
            technique_sources.emplace(lower(name), index);
            technique_sources.emplace(lower(name + "@" + effect_filename), index);
        }
        effects.push_back(std::move(record));
    }

    for (const auto &name : technique_names) {
        PresetTechnique technique;
        technique.name = name;
        const size_t separator = name.rfind('@');
        technique.runtime_name = separator == std::string::npos
            ? trim(name) : trim(name.substr(0, separator));
        const std::string requested_effect = separator == std::string::npos
            ? std::string() : trim(name.substr(separator + 1));

        const auto enabled_it = enabled.find(lower(name));
        technique.enabled = enabled_it != enabled.end() && enabled_it->second;

        auto source_it = technique_sources.find(lower(name));
        if (source_it == technique_sources.end() && requested_effect.empty())
            source_it = technique_sources.find(lower(technique.runtime_name));

        if (source_it == technique_sources.end()) {
            const std::string wanted = lower(technique.runtime_name);
            for (const auto &effect : effects) {
                if (lower(effect.path.stem().string()) == wanted &&
                    (requested_effect.empty() ||
                     lower(effect.path.filename().string()) == lower(requested_effect))) {
                    technique.effect_file = effect.path.filename().string();
                    technique.source_path = effect.path;
                    technique.status = effect.missing_dependency.empty() ? "UNSUPPORTED" : "MISSING";
                    technique.diagnostic = effect.missing_dependency.empty()
                        ? effect.compile_error : effect.missing_dependency;
                    break;
                }
            }
            if (technique.status.empty()) {
                technique.status = "MISSING";
                technique.diagnostic = requested_effect.empty()
                    ? "no .fx file exposing this technique was found in EffectSearchPaths"
                    : "the referenced effect file '" + requested_effect +
                      "' does not expose technique '" + technique.runtime_name + "'";
            }
        } else {
            const auto &effect = effects[source_it->second];
            if (!requested_effect.empty() &&
                lower(effect.path.filename().string()) != lower(requested_effect)) {
                technique.status = "MISSING";
                technique.diagnostic = "technique identifier points to '" + requested_effect +
                                       "' but the resolved source is '" +
                                       effect.path.filename().string() + "'";
            } else {
                technique.effect_file = effect.path.filename().string();
                technique.source_path = effect.path;
                if (!effect.missing_dependency.empty()) {
                    technique.status = "MISSING";
                    technique.diagnostic = effect.missing_dependency;
                } else if (!effect.compiled) {
                    technique.status = "UNSUPPORTED";
                    technique.diagnostic = effect.compile_error;
                } else {
                    technique.status = "AVAILABLE";
                }
            }
        }
        if (technique.status == "MISSING") ++out.missing_technique_count;
        if (technique.status == "UNSUPPORTED") ++out.unsupported_technique_count;
        out.techniques.push_back(std::move(technique));
    }
    return true;
}

bool set_technique_enabled(const std::filesystem::path &preset_path,
                           const std::string &technique,
                           bool enabled,
                           std::string &error) {
    error.clear();
    std::string text;
    if (!read_text(preset_path, MAX_PRESET_BYTES, text, error)) return false;
    std::istringstream input(text);
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(input, line)) lines.push_back(line);

    bool in_techniques = false, found_section = false, found_key = false;
    size_t technique_insert_at = lines.size();
    for (size_t i = 0; i < lines.size(); ++i) {
        const std::string t = trim(lines[i]);
        if (t.size() >= 2 && t.front() == '[' && t.back() == ']') {
            const bool is_techniques = lower(trim(t.substr(1, t.size() - 2))) == "techniques";
            if (in_techniques && !is_techniques) {
                technique_insert_at = i;
                in_techniques = false;
            }
            if (is_techniques) {
                found_section = true;
                in_techniques = true;
                technique_insert_at = i + 1;
            }
            continue;
        }
        if (!in_techniques) continue;
        technique_insert_at = i + 1;
        const size_t equal = lines[i].find('=');
        if (equal == std::string::npos || lower(trim(lines[i].substr(0, equal))) != lower(technique)) continue;
        size_t comment = std::string::npos;
        for (size_t j = equal + 1; j < lines[i].size(); ++j) {
            if ((lines[i][j] == ';' || lines[i][j] == '#') && j > 0 &&
                std::isspace(static_cast<unsigned char>(lines[i][j - 1]))) {
                comment = j;
                break;
            }
        }
        const std::string suffix = comment == std::string::npos ? std::string() : " " + trim(lines[i].substr(comment));
        lines[i] = lines[i].substr(0, equal + 1) + (enabled ? " true" : " false") + suffix;
        found_key = true;
        break;
    }

    if (!found_key) {
        if (!found_section) {
            if (!lines.empty() && !trim(lines.back()).empty()) lines.emplace_back();
            lines.emplace_back("[TECHNIQUES]");
            technique_insert_at = lines.size();
        }
        lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(technique_insert_at),
                     technique + (enabled ? "=true" : "=false"));
    }

    std::string output;
    for (const auto &entry : lines) output += entry + "\n";
    return write_atomic(preset_path, output, error);
}

} // namespace reshade
} // namespace mhgu


extern "C" int mhgu_reshade_preset_resolve_runtime(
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
    uint64_t *cache_generation,
    char *error_buffer,
    size_t error_capacity) {
    if (item_count) *item_count = 0;
    if (include_count) *include_count = 0;
    if (texture_count) *texture_count = 0;
    if (parameter_count) *parameter_count = 0;
    if (error_buffer && error_capacity) error_buffer[0] = '\0';
    if (!preset_path || !*preset_path || !shader_root || !items || !item_count ||
        !item_capacity || !include_paths || !include_capacity || !include_count ||
        !texture_paths || !texture_capacity || !texture_count ||
        !parameters || !parameter_capacity || !parameter_count ||
        !cache_generation || !error_buffer || error_capacity < 2) {
        if (error_buffer && error_capacity)
            std::snprintf(error_buffer, error_capacity, "invalid preset resolver arguments");
        return -1;
    }

    try {
    static std::mutex cache_mutex;
    static std::string cached_key;
    static std::vector<MhguReshadePresetTechnique> cached_items;
    static std::vector<std::string> cached_include_paths;
    static std::vector<std::string> cached_texture_paths;
    static std::vector<MhguReshadePresetParameter> cached_parameters;
    static std::string cached_error;
    static int cached_result = 0;
    static uint64_t cached_generation = 0;

    std::lock_guard<std::mutex> lock(cache_mutex);
    auto append_metadata = [](std::string &key, const std::filesystem::path &path) {
        std::error_code ec;
        const auto size = std::filesystem::file_size(path, ec);
        key += path.lexically_normal().generic_string();
        key += '|';
        key += ec ? "missing" : std::to_string(size);
        key += '|';
        ec.clear();
        const auto stamp = std::filesystem::last_write_time(path, ec);
        key += ec ? "no-time" : std::to_string(stamp.time_since_epoch().count());
        key += '\n';
    };

    auto make_cache_key = [&](const std::vector<MhguReshadePresetTechnique> &resolved,
                              const std::vector<std::string> &search_paths,
                              const std::vector<std::string> &texture_paths) {
        std::string key = std::string(preset_path) + "\n" + shader_root + "\n";
        append_metadata(key, std::filesystem::u8path(preset_path));
        append_metadata(key, std::filesystem::u8path(shader_root));
        for (const auto &path : search_paths)
            append_metadata(key, std::filesystem::u8path(path));
        for (const auto &path : texture_paths)
            append_metadata(key, std::filesystem::u8path(path));
        for (const auto &entry : resolved) {
            const auto path = std::filesystem::u8path(entry.effect_path);
            append_metadata(key, path);
            append_metadata(key, path.parent_path());
        }
        return key;
    };

    // The renderer polls this bridge every frame. Keep parsing and validation
    // cached, but invalidate when the preset, effect files, or search directories change.
    if (!cached_key.empty() && cached_key == make_cache_key(cached_items, cached_include_paths, cached_texture_paths)) {
        if (cached_items.size() > item_capacity ||
            cached_include_paths.size() > include_capacity ||
            cached_texture_paths.size() > texture_capacity ||
            cached_parameters.size() > parameter_capacity) {
            std::snprintf(error_buffer, error_capacity,
                          "preset exceeds the runtime technique/include-path capacity");
            return -1;
        }
        if (!cached_error.empty())
            std::snprintf(error_buffer, error_capacity, "%s", cached_error.c_str());
        if (*cache_generation != cached_generation) {
            if (!cached_items.empty())
                std::copy(cached_items.begin(), cached_items.end(), items);
            for (size_t i = 0; i < cached_include_paths.size(); ++i)
                std::snprintf(include_paths[i], MHGU_RESHADE_PRESET_PATH_MAX, "%s",
                              cached_include_paths[i].c_str());
            for (size_t i = 0; i < cached_texture_paths.size(); ++i)
                std::snprintf(texture_paths[i], MHGU_RESHADE_PRESET_PATH_MAX, "%s",
                              cached_texture_paths[i].c_str());
            if (!cached_parameters.empty())
                std::copy(cached_parameters.begin(), cached_parameters.end(), parameters);
        }
        *item_count = cached_items.size();
        *include_count = cached_include_paths.size();
        *texture_count = cached_texture_paths.size();
        *parameter_count = cached_parameters.size();
        *cache_generation = cached_generation;
        return cached_result;
    }

    mhgu::reshade::PresetInfo preset;
    std::string error;
    std::vector<MhguReshadePresetTechnique> resolved;
    std::vector<std::string> search_paths;
    std::vector<std::string> texture_roots;
    std::vector<MhguReshadePresetParameter> preset_parameters;
    int result = 1;
    if (!mhgu::reshade::load_preset(std::filesystem::u8path(preset_path),
                                    std::filesystem::u8path(shader_root),
                                    preset, error)) {
        error = error.empty() ? "could not parse ReShade preset" : error;
        result = -1;
    } else {
        const auto roots = mhgu::reshade::build_search_roots(
            std::filesystem::u8path(preset_path),
            std::filesystem::u8path(shader_root),
            preset.effect_search_paths);
        for (const auto &root : roots) {
            const std::string path = root.lexically_normal().string();
            if (path.empty() || path.size() >= MHGU_RESHADE_PRESET_PATH_MAX) {
                error = "an EffectSearchPaths entry exceeds the runtime path limit";
                result = -1;
                break;
            }
            if (search_paths.size() >= include_capacity) {
                error = "preset has too many EffectSearchPaths entries for the Vulkan runtime";
                result = -1;
                break;
            }
            search_paths.push_back(path);
        }

        if (result > 0) {
            const auto roots = mhgu::reshade::build_search_roots(
                std::filesystem::u8path(preset_path),
                std::filesystem::u8path(shader_root),
                preset.texture_search_paths);
            for (const auto &root : roots) {
                const std::string path = root.lexically_normal().string();
                if (path.empty() || path.size() >= MHGU_RESHADE_PRESET_PATH_MAX) {
                    error = "a TextureSearchPaths entry exceeds the runtime path limit";
                    result = -1;
                    break;
                }
                if (texture_roots.size() >= texture_capacity) {
                    error = "preset has too many TextureSearchPaths entries for the Vulkan runtime";
                    result = -1;
                    break;
                }
                texture_roots.push_back(path);
            }
        }

        if (result > 0) {
            preset_parameters.reserve(preset.parameters.size());
            for (const auto &parameter : preset.parameters) {
                MhguReshadePresetParameter entry = {};
                if (parameter.section.size() >= sizeof(entry.section) ||
                    parameter.name.empty() || parameter.name.size() >= sizeof(entry.name) ||
                    parameter.value.size() >= sizeof(entry.value)) {
                    error = "preset parameter '" + parameter.name +
                            "' exceeds the runtime metadata capacity";
                    result = -1;
                    break;
                }
                std::snprintf(entry.section, sizeof(entry.section), "%s", parameter.section.c_str());
                std::snprintf(entry.name, sizeof(entry.name), "%s", parameter.name.c_str());
                std::snprintf(entry.value, sizeof(entry.value), "%s", parameter.value.c_str());
                preset_parameters.push_back(entry);
                if (preset_parameters.size() > parameter_capacity) {
                    error = "preset contains more parameters than the Vulkan runtime capacity";
                    result = -1;
                    break;
                }
            }
        }

        if (result > 0) {
            resolved.reserve(preset.techniques.size());
            for (const auto &technique : preset.techniques) {
                if (!technique.enabled) continue;
                if (technique.status != "AVAILABLE" || technique.source_path.empty()) {
                    error = "enabled technique '" + technique.name + "' is " +
                            (technique.status.empty() ? std::string("unavailable") : technique.status) +
                            ": " + technique.diagnostic;
                    result = -1;
                    break;
                }
                MhguReshadePresetTechnique entry = {};
                const std::string path = technique.source_path.lexically_normal().string();
                const std::string runtime_name = technique.runtime_name.empty()
                    ? technique.name : technique.runtime_name;
                if (path.empty() || path.size() >= sizeof(entry.effect_path) ||
                    runtime_name.empty() || runtime_name.size() >= sizeof(entry.technique_name)) {
                    error = "technique '" + technique.name +
                            "' has a path or runtime name exceeding the runtime limit";
                    result = -1;
                    break;
                }
                std::snprintf(entry.effect_path, sizeof(entry.effect_path), "%s", path.c_str());
                std::snprintf(entry.technique_name, sizeof(entry.technique_name), "%s",
                              runtime_name.c_str());
                resolved.push_back(entry);
                if (resolved.size() > item_capacity) {
                    error = "preset has more enabled techniques than the runtime capacity";
                    result = -1;
                    break;
                }
            }
        }
        if (result > 0 && resolved.empty()) {
            error = "preset '" + preset.name + "' has no enabled techniques";
            result = 0;
        }
    }

    // Keep partially resolved paths on failure too, so editing a previously
    // unsupported enabled effect invalidates the failure cache on the next poll.
    cached_items = resolved;
    cached_include_paths = search_paths;
    cached_texture_paths = texture_roots;
    cached_parameters = preset_parameters;
    cached_error = error;
    cached_result = result;
    ++cached_generation;
    if (!cached_generation) ++cached_generation;
    cached_key = make_cache_key(cached_items, cached_include_paths, cached_texture_paths);

    if (!cached_error.empty())
        std::snprintf(error_buffer, error_capacity, "%s", cached_error.c_str());
    if (!cached_items.empty())
        std::copy(cached_items.begin(), cached_items.end(), items);
    for (size_t i = 0; i < cached_include_paths.size(); ++i)
        std::snprintf(include_paths[i], MHGU_RESHADE_PRESET_PATH_MAX, "%s",
                      cached_include_paths[i].c_str());
    for (size_t i = 0; i < cached_texture_paths.size(); ++i)
        std::snprintf(texture_paths[i], MHGU_RESHADE_PRESET_PATH_MAX, "%s",
                      cached_texture_paths[i].c_str());
    if (!cached_parameters.empty())
        std::copy(cached_parameters.begin(), cached_parameters.end(), parameters);
    *item_count = cached_items.size();
    *include_count = cached_include_paths.size();
    *texture_count = cached_texture_paths.size();
    *parameter_count = cached_parameters.size();
    *cache_generation = cached_generation;
    return cached_result;
    } catch (const std::exception &exception) {
        std::snprintf(error_buffer, error_capacity, "preset resolver exception: %.900s", exception.what());
        return -1;
    } catch (...) {
        std::snprintf(error_buffer, error_capacity, "preset resolver failed with an unknown exception");
        return -1;
    }

}


