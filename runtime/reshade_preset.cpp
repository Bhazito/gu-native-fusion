#include "reshade_preset.h"
#include "reshade_preset_runtime.h"

#include "reshade_fx.h"
#include "config.h"
#include "diag.h"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <utility>
#include <cstddef>
#include <exception>
#include <fstream>
#include <functional>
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
constexpr size_t MAX_EFFECT_FILES = 4096;
constexpr size_t MAX_TECHNIQUES = 2048;
constexpr size_t MAX_INI_ITEMS = 8192;
constexpr size_t MAX_SEARCH_DEPTH = 12;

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


bool parse_preprocessor_definition_list(const std::string &value,
                                        const std::string &section,
                                        std::vector<PresetPreprocessorDefinition> &definitions,
                                        std::string &error) {
    std::vector<std::string> entries;
    std::string current;
    for (size_t i = 0; i < value.size();) {
        if (value[i] == ',' && i + 1 < value.size() && value[i + 1] == ',') {
            current.push_back(',');
            i += 2;
        } else if (value[i] == ',') {
            const std::string entry = trim(current);
            if (!entry.empty()) entries.push_back(entry);
            current.clear();
            ++i;
        } else {
            current.push_back(value[i++]);
        }
    }
    const std::string last = trim(current);
    if (!last.empty()) entries.push_back(last);

    for (const std::string &entry : entries) {
        const size_t equals = entry.find('=');
        const std::string name = trim(entry.substr(0, equals));
        const std::string macro_value = equals == std::string::npos
            ? std::string() : trim(entry.substr(equals + 1));
        const bool valid_name = !name.empty() &&
            ((name[0] >= 'A' && name[0] <= 'Z') ||
             (name[0] >= 'a' && name[0] <= 'z') || name[0] == '_') &&
            std::all_of(name.begin() + 1, name.end(), [](unsigned char c) {
                return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                       (c >= '0' && c <= '9') || c == '_';
            });
        if (!valid_name) {
            error = "invalid ReShade PreprocessorDefinitions macro name '" + name + "'";
            return false;
        }
        if (section.size() >= MHGU_RESHADE_PRESET_SECTION_MAX ||
            name.size() >= MHGU_RESHADE_PRESET_PARAMETER_NAME_MAX ||
            macro_value.size() >= MHGU_RESHADE_PRESET_PARAMETER_VALUE_MAX) {
            error = "ReShade PreprocessorDefinitions entry '" + name +
                    "' exceeds the runtime metadata capacity";
            return false;
        }
        definitions.push_back({section, name, macro_value});
        if (definitions.size() > MHGU_RESHADE_PRESET_MAX_PREPROCESSOR_DEFINITIONS) {
            error = "preset contains too many PreprocessorDefinitions entries";
            return false;
        }
    }
    return true;
}

std::vector<std::pair<std::string, std::string>> effect_macro_definitions(
    const std::filesystem::path &effect_path,
    const std::vector<PresetPreprocessorDefinition> &definitions) {
    const std::string filename = lower(effect_path.filename().string());
    std::vector<std::pair<std::string, std::string>> result;
    std::set<std::string> used;
    for (int scope = 0; scope < 2; ++scope) {
        for (const auto &definition : definitions) {
            const bool applies = scope == 0
                ? !definition.section.empty() && lower(definition.section) == filename
                : definition.section.empty();
            if (!applies || !used.insert(definition.name).second) continue;
            result.emplace_back(definition.name, definition.value);
        }
    }
    if (filename == "martysmods_mxao.fx" &&
        used.insert("_MARTYSMODS_GLOBAL_FOV").second) {
        float degrees = config_last_projection_fovy_degrees();
        const bool fallback = !std::isfinite(degrees) || degrees <= 1.0f || degrees >= 179.0f;
        if (fallback) degrees = 60.0f;
        degrees = std::floor(degrees * 1000.0f + 0.5f) / 1000.0f;
        char value[32] = {};
        std::snprintf(value, sizeof value, "%.3f", degrees);
        result.emplace_back("_MARTYSMODS_GLOBAL_FOV", value);
        diag_log_detail("[shader][reshade][detail] preset validation MXAO FOV degrees=%s source=%s\n",
                        value, fallback ? "Fallback 60 degrees" : "Automatic camera projection");
    }
    return result;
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

/* An @Effect reference may be a legacy basename or a package-relative path.
   Reject traversal and absolute references so a preset cannot escape its library. */
bool normalise_effect_reference(const std::string &value,
                                std::string &normalised,
                                bool &has_path) {
    normalised.clear();
    has_path = false;
    if (value.empty() || value.size() > 512) return false;
    std::string portable = value;
    std::replace(portable.begin(), portable.end(), '\\', '/');
    while (portable.rfind("./", 0) == 0) portable.erase(0, 2);
    if (portable.empty() || portable.front() == '/') return false;
    size_t start = 0;
    while (start <= portable.size()) {
        const size_t slash = portable.find('/', start);
        const size_t end = slash == std::string::npos ? portable.size() : slash;
        const std::string part = portable.substr(start, end - start);
        if (part == ".." || part.empty()) return false;
        for (unsigned char ch : part)
            if (ch < 0x20 || ch == 0x7f || ch == ':') return false;
        if (slash == std::string::npos) break;
        start = slash + 1;
    }
    const auto path = std::filesystem::u8path(portable).lexically_normal();
    if (is_absolute_any(path)) return false;
    for (const auto &part : path)
        if (part == "..") return false;
    normalised = lower(path.generic_string());
    has_path = normalised.find('/') != std::string::npos;
    return !normalised.empty();
}

bool effect_path_matches_reference(const std::filesystem::path &effect_path,
                                   const std::filesystem::path &shader_root,
                                   const std::string &reference) {
    if (reference.empty() || reference.find('/') == std::string::npos) return false;
    const auto relative = effect_path.lexically_normal().lexically_relative(shader_root.lexically_normal());
    if (relative.empty() || relative.is_absolute()) return false;
    for (const auto &part : relative)
        if (part == "..") return false;
    const std::string candidate = lower(relative.generic_string());
    if (candidate == reference) return true;
    if (candidate.size() <= reference.size()) return false;
    const size_t offset = candidate.size() - reference.size();
    return candidate[offset - 1] == '/' && candidate.compare(offset, reference.size(), reference) == 0;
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

    /* Community packs frequently split an effect from shared .fxh files or textures.
       Expose each package's conventional asset folders as deterministic fallback roots,
       while keeping the package-local roots first to prevent accidental cross-binding. */
    const auto library_root = (shader_root / "library").lexically_normal();
    std::vector<std::filesystem::path> package_roots;
    std::error_code ec;
    if (std::filesystem::is_directory(library_root, ec) && !ec) {
        std::filesystem::recursive_directory_iterator it(
            library_root, std::filesystem::directory_options::skip_permission_denied, ec), end;
        while (!ec && it != end) {
            std::error_code link_error;
            if (it->is_symlink(link_error) || link_error) {
                it.disable_recursion_pending();
                it.increment(ec);
                continue;
            }
            const auto directory = it->path().filename().string();
            std::error_code type_error;
            if (it->is_directory(type_error) && !type_error) {
                if (!directory.empty() && directory[0] == '.' &&
                    (directory.find(".importing-") != std::string::npos ||
                     directory.find(".previous") != std::string::npos ||
                     directory == ".nested-archives")) {
                    it.disable_recursion_pending();
                } else {
                    const std::string folded = lower(directory);
                    if (folded == "shaders" || folded == "computeshaders" ||
                        folded == "textures" || folded == "include" ||
                        folded == "shader library")
                        package_roots.push_back(it->path().lexically_normal());
                    if (it.depth() >= static_cast<int>(MAX_SEARCH_DEPTH))
                        it.disable_recursion_pending();
                }
            }
            it.increment(ec);
        }
    }
    std::sort(package_roots.begin(), package_roots.end(),
              [](const auto &a, const auto &b) {
                  return lower(a.generic_string()) < lower(b.generic_string());
              });
    for (const auto &root : package_roots) {
        if (roots.size() >= MHGU_RESHADE_PRESET_MAX_SEARCH_PATHS)
            break;
        add_unique_path(roots, root);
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
            const std::string directory_name = it->path().filename().string();
            std::error_code directory_error;
            if (it->is_directory(directory_error) && !directory_error && !directory_name.empty() &&
                directory_name[0] == '.' &&
                (directory_name.find(".importing-") != std::string::npos ||
                 directory_name.find(".previous") != std::string::npos ||
                 directory_name == ".nested-archives")) {
                it.disable_recursion_pending();
                it.increment(ec);
                continue;
            }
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
    std::sort(files.begin(), files.end(), [](const auto &a, const auto &b) {
        return lower(a.lexically_normal().generic_string()) <
               lower(b.lexically_normal().generic_string());
    });
}

bool has_child_directory_ci(const std::filesystem::path &parent, const std::string &wanted) {
    std::error_code ec;
    for (std::filesystem::directory_iterator it(parent, ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code type_error;
        if (it->is_directory(type_error) && !type_error &&
            lower(it->path().filename().string()) == wanted) return true;
    }
    return false;
}

std::filesystem::path package_root_for_effect(const std::filesystem::path &effect_file,
                                              const std::filesystem::path &shader_root) {
    std::filesystem::path cursor = effect_file.parent_path();
    for (size_t i = 0; i < MAX_SEARCH_DEPTH + 4 && !cursor.empty(); ++i) {
        if (cursor.lexically_normal() == shader_root.lexically_normal())
            return shader_root.lexically_normal();
        const std::string directory = lower(cursor.filename().string());
        if (directory == "shaders" || directory == "textures" || directory == "computeshaders")
            return cursor.parent_path().lexically_normal();
        if (has_child_directory_ci(cursor, "shaders") && has_child_directory_ci(cursor, "textures"))
            return cursor.lexically_normal();
        if (cursor == cursor.parent_path()) break;
        cursor = cursor.parent_path();
    }
    return effect_file.parent_path().lexically_normal();
}

bool path_within(const std::filesystem::path &root, const std::filesystem::path &candidate) {
    const auto relative = candidate.lexically_normal().lexically_relative(root.lexically_normal());
    if (relative.empty()) return candidate.lexically_normal() == root.lexically_normal();
    for (const auto &part : relative) if (part == "..") return false;
    return !relative.is_absolute();
}

bool canonical_within(const std::filesystem::path &root, const std::filesystem::path &candidate) {
    std::error_code root_error, candidate_error;
    const auto canonical_root = std::filesystem::weakly_canonical(root, root_error);
    const auto canonical_candidate = std::filesystem::weakly_canonical(candidate, candidate_error);
    if (root_error || candidate_error) return false;
    return path_within(canonical_root, canonical_candidate);
}

bool resolve_case_path(const std::filesystem::path &base,
                       const std::filesystem::path &relative,
                       const std::filesystem::path &package_root,
                       std::filesystem::path &resolved) {
    if (relative.is_absolute()) return false;
    std::filesystem::path current = base;
    for (const auto &part : relative.lexically_normal()) {
        if (part.empty() || part == ".") continue;
        if (part == "..") {
            current = current.parent_path();
        } else {
            std::error_code ec;
            if (!std::filesystem::is_directory(current, ec) || ec ||
                !canonical_within(package_root, current)) return false;
            std::filesystem::path match;
            const std::string wanted = lower(part.string());
            for (std::filesystem::directory_iterator it(current, ec), end; !ec && it != end; it.increment(ec)) {
                std::error_code link_error;
                if (it->is_symlink(link_error) || link_error) continue;
                if (lower(it->path().filename().string()) == wanted) {
                    if (!match.empty()) return false;
                    match = it->path();
                }
            }
            if (ec || match.empty()) return false;
            current = match;
        }
        if (!path_within(package_root, current) || !canonical_within(package_root, current)) return false;
    }
    std::error_code ec;
    if (!std::filesystem::is_regular_file(current, ec) || ec ||
        !canonical_within(package_root, current)) return false;
    resolved = current.lexically_normal();
    return true;
}

bool resolve_dependency(const std::filesystem::path &effect_file,
                        const std::string &dependency,
                        const std::filesystem::path &package_root,
                        const std::vector<std::filesystem::path> &extra_roots,
                        std::filesystem::path &resolved) {
    std::string portable = dependency;
    std::replace(portable.begin(), portable.end(), '\\', '/');
    while (portable.rfind("./", 0) == 0) portable.erase(0, 2);
    const auto relative = std::filesystem::u8path(portable).lexically_normal();
    if (relative.empty() || relative.is_absolute()) return false;

    std::vector<std::filesystem::path> bases = {
        effect_file.parent_path(), package_root,
        package_root / "Shaders", package_root / "Textures", package_root / "Include"
    };
    std::set<std::string> seen;
    for (const auto &base : bases) {
        const auto key = base.lexically_normal().generic_string();
        if (!seen.insert(key).second) continue;
        if (resolve_case_path(base, relative, package_root, resolved)) return true;
    }
    // Explicit INI search paths remain supported, but never treat the common shader root
    // as a recursive package pool. That would bind same-named includes from other packs.
    for (const auto &base : extra_roots) {
        const auto key = base.lexically_normal().generic_string();
        if (!seen.insert(key).second || path_within(base, package_root)) continue;
        if (resolve_case_path(base, relative, base, resolved)) return true;
    }

    const std::string wanted = lower(relative.filename().string());
    std::filesystem::path match;
    std::error_code ec;
    std::filesystem::recursive_directory_iterator it(
        package_root, std::filesystem::directory_options::skip_permission_denied, ec), end;
    while (!ec && it != end) {
        std::error_code link_error;
        if (it->is_symlink(link_error) || link_error) {
            it.disable_recursion_pending();
            it.increment(ec);
            continue;
        }
        if (it.depth() > static_cast<int>(MAX_SEARCH_DEPTH + 4)) {
            it.disable_recursion_pending();
            it.increment(ec);
            continue;
        }
        std::error_code file_ec;
        if (it->is_regular_file(file_ec) && !file_ec &&
            lower(it->path().filename().string()) == wanted &&
            canonical_within(package_root, it->path())) {
            if (!match.empty()) return false; // Do not guess between duplicate basenames.
            match = it->path();
        }
        it.increment(ec);
    }
    if (!ec && !match.empty()) {
        resolved = match.lexically_normal();
        return true;
    }
    return false;
}

std::string missing_dependencies(const std::filesystem::path &effect_file,
                                 const std::filesystem::path &preset_path,
                                 const std::filesystem::path &shader_root,
                                 const std::vector<std::filesystem::path> &effect_roots,
                                 const std::vector<std::filesystem::path> &texture_roots) {
    const auto package_root = package_root_for_effect(effect_file, shader_root);
    std::vector<std::filesystem::path> extra_effect_roots, extra_texture_roots;
    for (const auto &root : effect_roots)
        if (root != shader_root && root != preset_path.parent_path()) extra_effect_roots.push_back(root);
    for (const auto &root : texture_roots)
        if (root != shader_root && root != preset_path.parent_path()) extra_texture_roots.push_back(root);
    std::set<std::string> visited;
    std::vector<std::string> missing;
    bool scan_limited = false;

    std::function<void(const std::filesystem::path &, size_t)> visit;
    visit = [&](const std::filesystem::path &path, size_t depth) {
        const std::string key = path.lexically_normal().generic_string();
        if (visited.count(key)) return;
        if (depth > MAX_SEARCH_DEPTH + 8 || visited.size() >= 128) {
            scan_limited = true;
            return;
        }
        visited.insert(key);

        std::string source, read_error;
        if (!read_text(path, MAX_EFFECT_BYTES, source, read_error)) {
            missing.push_back("unreadable dependency: " + path.filename().string());
            return;
        }
        std::istringstream lines(source);
        std::string line;
        std::vector<bool> optional_conditions;
        while (std::getline(lines, line)) {
            const std::string folded = lower(line);
            const size_t first_non_space = line.find_first_not_of(" \\t");
            const bool directive_line = first_non_space != std::string::npos && line[first_non_space] == '#';
            const std::string directive = directive_line ? trim(folded.substr(first_non_space + 1)) : std::string();
            if (directive.rfind("if", 0) == 0 &&
                (directive.size() == 2 || std::isspace(static_cast<unsigned char>(directive[2])))) {
                optional_conditions.push_back(directive.find("exists") != std::string::npos);
            } else if ((directive.rfind("else", 0) == 0 || directive.rfind("elif", 0) == 0) &&
                       !optional_conditions.empty()) {
                optional_conditions.back() = false;
            } else if (directive.rfind("endif", 0) == 0 && !optional_conditions.empty()) {
                optional_conditions.pop_back();
            }
            const bool optional_include = std::find(optional_conditions.begin(), optional_conditions.end(), true) != optional_conditions.end();
            const size_t include = directive.rfind("include", 0) == 0 ? first_non_space + 1 +
                directive.find("include") : std::string::npos;
            if (include != std::string::npos) {
                const size_t first = line.find_first_of("\"<", include + 8);
                if (first != std::string::npos) {
                    const char close = line[first] == '<' ? '>' : '"';
                    const size_t last = line.find(close, first + 1);
                    if (last != std::string::npos) {
                        const std::string dep = trim(line.substr(first + 1, last - first - 1));
                        std::filesystem::path resolved;
                        if (!resolve_dependency(path, dep, package_root, extra_effect_roots, resolved)) {
                            if (!optional_include) missing.push_back("missing include: " + dep);
                        } else
                            visit(resolved, depth + 1);
                    }
                }
            }

            const size_t first_text = line.find_first_not_of(" \\t");
            const bool comment_line = first_text == std::string::npos ||
                line.compare(first_text, 2, "//") == 0 || line.compare(first_text, 2, "/*") == 0 ||
                line.compare(first_text, 1, "*") == 0;
            const size_t source_key = comment_line ? std::string::npos : folded.find("source");
            const size_t source_equal = source_key == std::string::npos ? std::string::npos : folded.find('=', source_key + 6);
            if (source_equal != std::string::npos) {
                for (size_t quote = line.find('"', source_equal + 1); quote != std::string::npos;) {
                    const size_t last = line.find('"', quote + 1);
                    if (last == std::string::npos) break;
                    const std::string value = trim(line.substr(quote + 1, last - quote - 1));
                    if (has_extension(std::filesystem::u8path(value), ".png") ||
                        has_extension(std::filesystem::u8path(value), ".dds") ||
                        has_extension(std::filesystem::u8path(value), ".jpg") ||
                        has_extension(std::filesystem::u8path(value), ".jpeg") ||
                        has_extension(std::filesystem::u8path(value), ".bmp") ||
                        has_extension(std::filesystem::u8path(value), ".tga") ||
                        has_extension(std::filesystem::u8path(value), ".hdr") ||
                        has_extension(std::filesystem::u8path(value), ".tif") ||
                        has_extension(std::filesystem::u8path(value), ".tiff")) {
                        std::filesystem::path resolved;
                        if (!resolve_dependency(path, value, package_root, extra_texture_roots, resolved))
                            missing.push_back("missing texture: " + value);
                    }
                    quote = line.find('"', last + 1);
                }
            }
        }
    };
    visit(effect_file, 0);
    if (scan_limited) missing.push_back("dependency scan limit exceeded");
    if (missing.empty()) return {};
    std::string result = missing.front();
    if (missing.size() > 1) result += " (and " + std::to_string(missing.size() - 1) + " more)";
    return result;
}

std::vector<std::filesystem::path> effect_include_roots(
    const std::filesystem::path &effect_file,
    const std::filesystem::path &preset_path,
    const std::filesystem::path &shader_root,
    const std::vector<std::filesystem::path> &configured_roots) {
    const auto package_root = package_root_for_effect(effect_file, shader_root);
    std::vector<std::filesystem::path> roots;
    add_unique_path(roots, effect_file.parent_path());
    add_unique_path(roots, package_root);
    add_unique_path(roots, package_root / "Shaders");
    add_unique_path(roots, package_root / "Textures");
    add_unique_path(roots, package_root / "Include");
    for (const auto &root : configured_roots) {
        if (root == shader_root || root == preset_path.parent_path()) continue;
        add_unique_path(roots, root);
    }
    return roots;
}

std::string compile_effect(const std::filesystem::path &path,
                           const std::vector<std::filesystem::path> &include_roots,
                           const std::vector<PresetPreprocessorDefinition> &preset_definitions,
                           std::vector<std::string> &techniques) {
    const auto compile_started = std::chrono::steady_clock::now();
    techniques.clear();
    diag_log_detail("[shader][reshade][detail] preset FX validation begin path=%s include_roots=%zu\n",
                    path.string().c_str(), include_roots.size());
    char diagnostic[4096] = {};
    std::vector<std::string> include_path_strings;
    std::vector<const char *> include_path_ptrs;
    include_path_strings.reserve(include_roots.size());
    include_path_ptrs.reserve(include_roots.size());
    for (const auto &root : include_roots)
        include_path_strings.push_back(root.string());
    for (const auto &root : include_path_strings)
        include_path_ptrs.push_back(root.c_str());
    const auto effective_pairs = effect_macro_definitions(path, preset_definitions);
    std::vector<MhguReshadeFxMacroDefinition> macro_definitions;
    macro_definitions.reserve(effective_pairs.size());
    for (const auto &definition : effective_pairs)
        macro_definitions.push_back({definition.first.c_str(), definition.second.c_str()});
    // Static library inspection has no live VkDevice from which to query GPU identifiers.
    // Use the same neutral Vulkan renderer base as the ReShadeFX host's no-device fallback.
    const MhguReshadeFxEnvironment environment = {
        1280, 720, 0, 0, 0x20000u, 0, 0, 8, 0
    };
    MhguReshadeFx *effect = mhgu_reshade_fx_compile_file(path.string().c_str(), &environment,
                                                         include_path_ptrs.data(), include_path_ptrs.size(),
                                                         macro_definitions.data(), macro_definitions.size(),
                                                         diagnostic, sizeof diagnostic);
    if (!effect) {
        const std::string failure = diagnostic[0] ? diagnostic : "ReShade FX compiler rejected this effect";
        const double elapsed_ms = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - compile_started).count();
        diag_log_detail("[shader][reshade][detail] preset FX validation failed path=%s elapsed_ms=%.2f reason=%s\n",
                        path.string().c_str(), elapsed_ms, failure.c_str());
        return failure;
    }
    const size_t count = mhgu_reshade_fx_technique_count(effect);
    for (size_t i = 0; i < count; ++i) {
        MhguReshadeFxTechniqueInfo info = {};
        if (mhgu_reshade_fx_get_technique(effect, i, &info) && info.name[0])
            techniques.emplace_back(info.name);
    }
    mhgu_reshade_fx_destroy(effect);
    const double elapsed_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - compile_started).count();
    diag_log_detail("[shader][reshade][detail] preset FX validation complete path=%s techniques=%zu elapsed_ms=%.2f\n",
                    path.string().c_str(), techniques.size(), elapsed_ms);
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
    const auto preset_started = std::chrono::steady_clock::now();
    diag_log_detail("[shader][reshade][detail] preset load begin path=%s shader_root=%s\n",
                    preset_path.string().c_str(), shader_root.string().c_str());
    std::string text;
    if (!read_text(preset_path, MAX_PRESET_BYTES, text, error)) {
        diag_log_detail("[shader][reshade][detail] preset read failed path=%s reason=%s\n",
                        preset_path.string().c_str(), error.c_str());
        return false;
    }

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
        if (key == "preprocessordefinitions") {
            if (!parse_preprocessor_definition_list(item.value, item.section,
                                                    out.preprocessor_definitions, error)) {
                diag_log_detail("[shader][reshade][detail] preset macro parse failed section=%s value=%s reason=%s\n",
                                item.section.c_str(), item.value.c_str(), error.c_str());
                return false;
            }
        } else if (key == "effectsearchpaths") {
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
    diag_log_detail("[shader][reshade][detail] preset search roots effect_roots=%zu texture_roots=%zu declared_effect_paths=%zu declared_texture_paths=%zu techniques=%zu parameters=%zu\n",
                    effect_roots.size(), texture_roots.size(), out.effect_search_paths.size(),
                    out.texture_search_paths.size(), technique_names.size(), out.parameters.size());
    for (size_t i = 0; i < effect_roots.size() && i < 64; ++i)
        diag_log_detail("[shader][reshade][detail] resolved EffectSearchPaths[%zu]=%s\n",
                        i, effect_roots[i].string().c_str());
    for (size_t i = 0; i < texture_roots.size() && i < 64; ++i)
        diag_log_detail("[shader][reshade][detail] resolved TextureSearchPaths[%zu]=%s\n",
                        i, texture_roots[i].string().c_str());
    std::vector<std::filesystem::path> effect_files;
    enumerate_fx_files(effect_roots, effect_files);
    out.source_effect_count = effect_files.size();

    // Classic presets may refer to an effect basename or a package-relative path. Enumerate the whole
    // library for diagnostics, but compile only candidate files named by the preset.
    std::set<std::string> requested_effects;
    bool has_requested_effects = false;
    for (const auto &name : technique_names) {
        const size_t separator = name.rfind('@');
        if (separator != std::string::npos) {
            const std::string raw_reference = trim(name.substr(separator + 1));
            if (!raw_reference.empty()) has_requested_effects = true;
            std::string requested;
            bool has_path = false;
            if (normalise_effect_reference(raw_reference, requested, has_path))
                requested_effects.insert(requested);
        }
    }

    std::vector<EffectRecord> effects;
    effects.reserve(effect_files.size());
    std::map<std::string, std::vector<size_t>> technique_source_candidates;
    for (const auto &path : effect_files) {
        EffectRecord record;
        record.path = path;
        bool candidate = !has_requested_effects;
        for (const auto &reference : requested_effects) {
            if (reference.find('/') == std::string::npos) {
                if (reference == lower(path.filename().string())) {
                    candidate = true;
                    break;
                }
            } else if (effect_path_matches_reference(path, shader_root, reference)) {
                candidate = true;
                break;
            }
        }
        if (candidate) {
            record.missing_dependency = missing_dependencies(path, preset_path, shader_root, effect_roots, texture_roots);
            const auto include_roots = effect_include_roots(path, preset_path, shader_root, effect_roots);
            diag_log_detail("[shader][reshade][detail] preset effect candidate path=%s dependency_state=%s include_roots=%zu\n",
                            path.string().c_str(),
                            record.missing_dependency.empty() ? "resolved" : record.missing_dependency.c_str(),
                            include_roots.size());
            record.compile_error = compile_effect(path, include_roots,
                                                       out.preprocessor_definitions,
                                                       record.techniques);
            record.compiled = record.compile_error.empty();
        } else {
            record.compile_error = "not compiled during preset scan (not referenced by this preset)";
        }
        const std::string effect_filename = path.filename().string();
        effects.push_back(std::move(record));
        const size_t index = effects.size() - 1;
        for (const auto &name : effects[index].techniques) {
            const std::string short_key = lower(name);
            const std::string qualified_key = lower(name + "@" + effect_filename);
            for (const auto &key : {short_key, qualified_key}) {
                auto &candidates = technique_source_candidates[key];
                if (candidates.empty() || candidates.back() != index)
                    candidates.push_back(index);
            }
        }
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

        std::string requested_reference;
        bool requested_reference_has_path = false;
        const bool requested_reference_valid = requested_effect.empty() ||
            normalise_effect_reference(requested_effect, requested_reference, requested_reference_has_path);
        const std::string requested_leaf = requested_effect.empty()
            ? std::string() : std::filesystem::u8path(requested_reference_valid
                ? requested_reference : requested_effect).filename().string();
        const std::string source_key = requested_effect.empty()
            ? lower(technique.runtime_name)
            : lower(technique.runtime_name + "@" + requested_leaf);

        size_t resolved_source = (size_t)-1;
        bool ambiguous_source = false;
        if (requested_reference_valid) {
            const auto source_candidates = technique_source_candidates.find(source_key);
            if (source_candidates != technique_source_candidates.end()) {
                int best_quality = -1;
                std::vector<size_t> best_candidates;
                for (const size_t index : source_candidates->second) {
                    if (index >= effects.size()) continue;
                    const auto &candidate_effect = effects[index];
                    if (requested_reference_has_path &&
                        !effect_path_matches_reference(candidate_effect.path, shader_root, requested_reference))
                        continue;
                    const int quality = (candidate_effect.missing_dependency.empty() ? 2 : 0) +
                                        (candidate_effect.compiled ? 1 : 0);
                    if (quality > best_quality) {
                        best_quality = quality;
                        best_candidates.clear();
                        best_candidates.push_back(index);
                    } else if (quality == best_quality) {
                        best_candidates.push_back(index);
                    }
                }
                if (best_candidates.size() == 1)
                    resolved_source = best_candidates.front();
                else if (best_candidates.size() > 1)
                    ambiguous_source = true;
            }
        }

        if (!requested_reference_valid) {
            technique.status = "MISSING";
            technique.diagnostic = "unsafe or invalid relative effect path after '@'";
        } else if (ambiguous_source) {
            technique.status = "MISSING";
            technique.diagnostic = "ambiguous effect reference '" + requested_effect +
                "' matches multiple equally valid .fx files; specify a longer package-relative path after '@'";
        } else if (resolved_source == (size_t)-1) {
            const std::string wanted = lower(technique.runtime_name);
            size_t fallback_source = (size_t)-1;
            size_t fallback_matches = 0;
            for (size_t i = 0; i < effects.size(); ++i) {
                const auto &effect = effects[i];
                const bool requested_file_found = !requested_effect.empty() &&
                    (requested_reference_has_path
                        ? effect_path_matches_reference(effect.path, shader_root, requested_reference)
                        : lower(effect.path.filename().string()) == lower(requested_leaf));
                const bool stem_found = lower(effect.path.stem().string()) == wanted;
                if (requested_file_found || (requested_effect.empty() && stem_found)) {
                    fallback_source = i;
                    ++fallback_matches;
                }
            }
            if (fallback_matches > 1) {
                technique.status = "MISSING";
                technique.diagnostic = "ambiguous .fx source for technique '" +
                    technique.runtime_name + "'; specify its package-relative path after '@'";
            } else if (fallback_matches == 1) {
                const auto &effect = effects[fallback_source];
                technique.effect_file = effect.path.filename().string();
                technique.source_path = effect.path;
                technique.status = effect.missing_dependency.empty() ? "UNSUPPORTED" : "MISSING";
                technique.diagnostic = effect.missing_dependency;
                const std::string not_declared = "effect file '" + effect.path.filename().string() +
                    "' does not declare technique '" + technique.runtime_name + "'";
                if (!technique.diagnostic.empty()) technique.diagnostic += "; " + not_declared;
                else technique.diagnostic = not_declared;
                if (!effect.compiled && !effect.compile_error.empty()) {
                    if (!technique.diagnostic.empty()) technique.diagnostic += "; ";
                    technique.diagnostic += "FX compile failed: " + effect.compile_error;
                }
            } else {
                technique.status = "MISSING";
                technique.diagnostic = requested_effect.empty()
                    ? "no .fx file exposing this technique was found in EffectSearchPaths"
                    : "the referenced effect file '" + requested_effect +
                      "' does not expose technique '" + technique.runtime_name + "'";
            }
        } else {
            const auto &effect = effects[resolved_source];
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
        diag_log_detail("[shader][reshade][detail] preset source selection technique=%s reference=%s path=%s result=%s\n",
                        technique.runtime_name.c_str(), requested_effect.empty() ? "<auto>" : requested_effect.c_str(),
                        technique.source_path.empty() ? "<unresolved>" : technique.source_path.string().c_str(),
                        ambiguous_source ? "ambiguous" :
                            !requested_reference_valid ? "invalid-reference" :
                            technique.status.c_str());
        if (technique.status == "MISSING") ++out.missing_technique_count;
        if (technique.status == "UNSUPPORTED") ++out.unsupported_technique_count;
        diag_log_detail("[shader][reshade][detail] preset technique status=%s enabled=%u effect=%s diagnostic=%s\n",
                        technique.status.c_str(), (unsigned)technique.enabled,
                        technique.source_path.empty() ? "<unresolved>" : technique.source_path.string().c_str(),
                        technique.diagnostic.empty() ? "none" : technique.diagnostic.c_str());
        out.techniques.push_back(std::move(technique));
    }
    const double preset_elapsed_ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - preset_started).count();
    diag_log_detail("[shader][reshade][detail] preset load complete path=%s elapsed_ms=%.2f effects_scanned=%zu techniques=%zu missing=%zu unsupported=%zu\n",
                    preset_path.string().c_str(), preset_elapsed_ms, out.source_effect_count,
                    out.techniques.size(), out.missing_technique_count, out.unsupported_technique_count);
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
    MhguReshadePresetPreprocessorDefinition *preprocessor_definitions,
    size_t preprocessor_definition_capacity,
    size_t *preprocessor_definition_count,
    uint64_t *cache_generation,
    char *error_buffer,
    size_t error_capacity) {
    if (item_count) *item_count = 0;
    if (include_count) *include_count = 0;
    if (texture_count) *texture_count = 0;
    if (parameter_count) *parameter_count = 0;
    if (preprocessor_definition_count) *preprocessor_definition_count = 0;
    if (error_buffer && error_capacity) error_buffer[0] = '\0';
    if (!preset_path || !*preset_path || !shader_root || !items || !item_count ||
        !item_capacity || !include_paths || !include_capacity || !include_count ||
        !texture_paths || !texture_capacity || !texture_count ||
        !parameters || !parameter_capacity || !parameter_count ||
        !preprocessor_definitions || !preprocessor_definition_capacity ||
        !preprocessor_definition_count || !cache_generation || !error_buffer || error_capacity < 2) {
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
    static std::vector<MhguReshadePresetPreprocessorDefinition> cached_preprocessor_definitions;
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
        key += ec ? "no-time" : std::to_string(static_cast<long long>(stamp.time_since_epoch().count()));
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
            cached_parameters.size() > parameter_capacity ||
            cached_preprocessor_definitions.size() > preprocessor_definition_capacity) {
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
            if (!cached_preprocessor_definitions.empty())
                std::copy(cached_preprocessor_definitions.begin(),
                          cached_preprocessor_definitions.end(), preprocessor_definitions);
        }
        *item_count = cached_items.size();
        *include_count = cached_include_paths.size();
        *texture_count = cached_texture_paths.size();
        *parameter_count = cached_parameters.size();
        *preprocessor_definition_count = cached_preprocessor_definitions.size();
        *cache_generation = cached_generation;
        return cached_result;
    }

    mhgu::reshade::PresetInfo preset;
    std::string error;
    std::vector<MhguReshadePresetTechnique> resolved;
    std::vector<std::string> search_paths;
    std::vector<std::string> texture_roots;
    std::vector<MhguReshadePresetParameter> preset_parameters;
    std::vector<MhguReshadePresetPreprocessorDefinition> preset_preprocessor_definitions;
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
            preset_preprocessor_definitions.reserve(preset.preprocessor_definitions.size());
            for (const auto &definition : preset.preprocessor_definitions) {
                MhguReshadePresetPreprocessorDefinition entry = {};
                if (definition.section.size() >= sizeof(entry.section) ||
                    definition.name.empty() || definition.name.size() >= sizeof(entry.name) ||
                    definition.value.size() >= sizeof(entry.value)) {
                    error = "preset macro '" + definition.name +
                            "' exceeds the runtime metadata capacity";
                    result = -1;
                    break;
                }
                std::snprintf(entry.section, sizeof(entry.section), "%s", definition.section.c_str());
                std::snprintf(entry.name, sizeof(entry.name), "%s", definition.name.c_str());
                std::snprintf(entry.value, sizeof(entry.value), "%s", definition.value.c_str());
                preset_preprocessor_definitions.push_back(entry);
                if (preset_preprocessor_definitions.size() > preprocessor_definition_capacity) {
                    error = "preset contains more PreprocessorDefinitions than the runtime capacity";
                    result = -1;
                    break;
                }
            }
        }

        if (result > 0) {
            resolved.reserve(preset.techniques.size());
            size_t skipped_unavailable = 0;
            for (const auto &technique : preset.techniques) {
                if (!technique.enabled) continue;
                if (technique.status != "AVAILABLE" || technique.source_path.empty()) {
                    ++skipped_unavailable;
                    diag_log_detail("[shader][reshade][detail] preset technique skipped during resolution name=%s status=%s effect=%s reason=%s\n",
                                    technique.name.c_str(),
                                    technique.status.empty() ? "UNAVAILABLE" : technique.status.c_str(),
                                    technique.source_path.empty() ? "<unresolved>" : technique.source_path.string().c_str(),
                                    technique.diagnostic.empty() ? "no diagnostic supplied" : technique.diagnostic.c_str());
                    continue;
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
            if (result > 0 && skipped_unavailable && !resolved.empty()) {
                error = "skipped " + std::to_string(skipped_unavailable) +
                        " enabled technique(s) with missing or unsupported dependencies; remaining techniques will be loaded";
            }
        }
        if (result > 0 && resolved.empty()) {
            error = "preset '" + preset.name + "' has no enabled techniques with resolvable effect files";
            result = 0;
        }
    }

    // Keep partially resolved paths on failure too, so editing a previously
    // unsupported enabled effect invalidates the failure cache on the next poll.
    cached_items = resolved;
    cached_include_paths = search_paths;
    cached_texture_paths = texture_roots;
    cached_parameters = preset_parameters;
    cached_preprocessor_definitions = preset_preprocessor_definitions;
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
    if (!cached_preprocessor_definitions.empty())
        std::copy(cached_preprocessor_definitions.begin(),
                  cached_preprocessor_definitions.end(), preprocessor_definitions);
    *item_count = cached_items.size();
    *include_count = cached_include_paths.size();
    *texture_count = cached_texture_paths.size();
    *parameter_count = cached_parameters.size();
    *preprocessor_definition_count = cached_preprocessor_definitions.size();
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


