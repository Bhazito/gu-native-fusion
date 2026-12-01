#include "reshade.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "../../diag.h"
#include "../../reshade_fx.h"
#include "shaders.h"

extern bool vk_window_hdr(void);
extern bool vk_framegen_enabled(void);

#define RESHADE_MAX_BINDINGS 96
#define RESHADE_MAX_SAMPLERS 96
#define RESHADE_MAX_TEXTURES 128
#define RESHADE_MAX_PASSES 128
#define RESHADE_MAX_TARGETS 48
#define RESHADE_MAX_SPIRV_BYTES (16u << 20)
#define RESHADE_MAX_UNIFORM_BYTES (1u << 20)
#define RESHADE_MAX_EFFECT_BYTES (8u << 20)
#define RESHADE_MAX_TARGET_BYTES (192ull << 20)

typedef struct {
    MhguReshadeFxTextureInfo info;
    TexBackend backend;
    VmaAllocation memory;
    bool allocated;
} ReshadeTexture;

typedef struct {
    uint32_t binding;
    int32_t texture_index; /* -1 = the current COLOR/BackBuffer */
    VkSampler sampler;
    bool srgb;
} ReshadeSampler;

typedef struct {
    VkShaderModule vertex;
    VkShaderModule fragment;
    VkDescriptorSetLayout set_layouts[3];
    VkPipelineLayout layout;
    VkPipeline pipeline;
    VkRenderPass render_pass;
    ReshadeSampler samplers[RESHADE_MAX_SAMPLERS];
    size_t sampler_count;
    uint32_t vertex_count;
    VkPrimitiveTopology topology;
    int32_t output_texture; /* -1 = default backbuffer */
    bool clear_output;
    bool generate_mipmaps;
    bool uses_uniforms;
} ReshadePass;

typedef struct {
    TexBackend backend;
    VmaAllocation memory;
    bool allocated;
} ReshadeBackbuffer;

typedef struct {
    uint64_t key;
    bool key_valid;
    bool ready;
    char effect_path[512];
    ReshadeTexture textures[RESHADE_MAX_TEXTURES];
    size_t texture_count;
    ReshadePass passes[RESHADE_MAX_PASSES];
    size_t pass_count;
    ReshadeBackbuffer backbuffers[2];
    VkFormat backbuffer_format;
    uint8_t *uniform_data;
    size_t uniform_size;
    uint64_t estimated_target_bytes;
} ReshadeRuntime;

static ReshadeRuntime g_reshade;

static uint64_t reshade_hash_bytes(uint64_t h, const void *data, size_t size) {
    const uint8_t *p = (const uint8_t *)data;
    for (size_t i = 0; i < size; ++i) {
        h ^= p[i];
        h *= 1099511628211ull;
    }
    return h;
}

static uint64_t reshade_hash_string(uint64_t h, const char *s) {
    return reshade_hash_bytes(h, s, strlen(s));
}

static bool same_text_ci(const char *a, const char *b) {
    if (!a || !b) return false;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return false;
        ++a; ++b;
    }
    return *a == *b;
}

static bool read_marker(const char *root, const char *name, char *out, size_t capacity) {
    if (!root || !name || !out || capacity < 2) return false;
    char path[1400];
    int n = snprintf(path, sizeof path, "%s/%s", root, name);
    if (n <= 0 || (size_t)n >= sizeof path) return false;
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    size_t got = fread(out, 1, capacity - 1, f);
    bool overflow = !feof(f);
    fclose(f);
    if (overflow) { out[0] = '\0'; return false; }
    out[got] = '\0';
    while (got && (out[got - 1] == '\n' || out[got - 1] == '\r' ||
                   out[got - 1] == ' ' || out[got - 1] == '\t'))
        out[--got] = '\0';
    return got != 0;
}

static bool safe_fx_relative(const char *source, char *out, size_t capacity) {
    if (!source || !*source || !out || capacity < 2) return false;
    size_t length = strlen(source);
    if (length > 480 || source[0] == '/' || source[0] == '\\') return false;
    size_t part_start = 0;
    for (size_t i = 0; i <= length; ++i) {
        unsigned char ch = (unsigned char)source[i];
        if (i < length && (ch < 0x20 || ch == 0x7f || ch == ':')) return false;
        if (i < length && ch != '/' && ch != '\\') continue;
        size_t part_length = i - part_start;
        if (!part_length || (part_length == 1 && source[part_start] == '.') ||
            (part_length == 2 && source[part_start] == '.' && source[part_start + 1] == '.'))
            return false;
        part_start = i + 1;
    }
    const char *leaf = strrchr(source, '/');
    const char *back = strrchr(source, '\\');
    if (!leaf || (back && back > leaf)) leaf = back;
    leaf = leaf ? leaf + 1 : source;
    size_t leaf_len = strlen(leaf);
    if (leaf_len < 4) return false;
    const char *ext = leaf + leaf_len - 3;
    if (ext[0] != '.' || tolower((unsigned char)ext[1]) != 'f' ||
        tolower((unsigned char)ext[2]) != 'x') return false;
    if (length + 1 > capacity) return false;
    for (size_t i = 0; i < length; ++i) out[i] = source[i] == '\\' ? '/' : source[i];
    out[length] = '\0';
    return true;
}

static bool backbuffer_semantic(const MhguReshadeFxTextureInfo *texture) {
    if (!texture) return false;
    if (same_text_ci(texture->semantic, "COLOR") ||
        same_text_ci(texture->semantic, "BACKBUFFER"))
        return true;
    return !texture->semantic[0] &&
           (same_text_ci(texture->name, "BackBuffer") ||
            same_text_ci(texture->name, "BackBufferTex") ||
            same_text_ci(texture->unique_name, "BackBuffer") ||
            same_text_ci(texture->unique_name, "BackBufferTex"));
}

static int find_texture_index(const char *name) {
    /* Pass and sampler references use unique_name; prefer it over the display name. */
    for (size_t i = 0; i < g_reshade.texture_count; ++i)
        if (same_text_ci(g_reshade.textures[i].info.unique_name, name))
            return (int)i;
    for (size_t i = 0; i < g_reshade.texture_count; ++i)
        if (same_text_ci(g_reshade.textures[i].info.name, name))
            return (int)i;
    return -1;
}

/* ReShadeFX texture_format values are DXGI_FORMAT values, not VkFormat values. */
static VkFormat reshade_vk_format(int32_t format) {
    switch (format) {
    case 61: return VK_FORMAT_R8_UNORM;
    case 54: return VK_FORMAT_R16_SFLOAT;
    case 56: return VK_FORMAT_R16_UNORM;
    case 41: return VK_FORMAT_R32_SFLOAT;
    case 42: return VK_FORMAT_R32_UINT;
    case 43: return VK_FORMAT_R32_SINT;
    case 49: return VK_FORMAT_R8G8_UNORM;
    case 34: return VK_FORMAT_R16G16_SFLOAT;
    case 35: return VK_FORMAT_R16G16_UNORM;
    case 16: return VK_FORMAT_R32G32_SFLOAT;
    case 28: return VK_FORMAT_R8G8B8A8_UNORM;
    case 10: return VK_FORMAT_R16G16B16A16_SFLOAT;
    case 11: return VK_FORMAT_R16G16B16A16_UNORM;
    case 2: return VK_FORMAT_R32G32B32A32_SFLOAT;
    case 3: return VK_FORMAT_R32G32B32A32_UINT;
    case 4: return VK_FORMAT_R32G32B32A32_SINT;
    case 24: return VK_FORMAT_A2B10G10R10_UNORM_PACK32;
    case 26: return VK_FORMAT_B10G11R11_UFLOAT_PACK32;
    case 0: return VK_FORMAT_R8G8B8A8_UNORM; /* unknown: ReShade's default */
    default: return VK_FORMAT_UNDEFINED;
    }
}

static uint32_t format_bytes(VkFormat format) {
    switch (format) {
    case VK_FORMAT_R8_UNORM: return 1;
    case VK_FORMAT_R8G8_UNORM:
    case VK_FORMAT_R16_UNORM:
    case VK_FORMAT_R16_SFLOAT: return 2;
    case VK_FORMAT_R16G16_UNORM:
    case VK_FORMAT_R16G16_SFLOAT:
    case VK_FORMAT_R32_SFLOAT:
    case VK_FORMAT_R32_UINT:
    case VK_FORMAT_R32_SINT:
    case VK_FORMAT_R8G8B8A8_UNORM:
    case VK_FORMAT_R8G8B8A8_SRGB:
    case VK_FORMAT_B8G8R8A8_UNORM:
    case VK_FORMAT_B8G8R8A8_SRGB:
    case VK_FORMAT_A2B10G10R10_UNORM_PACK32:
    case VK_FORMAT_B10G11R11_UFLOAT_PACK32: return 4;
    case VK_FORMAT_R32G32_SFLOAT:
    case VK_FORMAT_R16G16B16A16_UNORM:
    case VK_FORMAT_R16G16B16A16_SFLOAT: return 8;
    case VK_FORMAT_R32G32B32A32_SFLOAT:
    case VK_FORMAT_R32G32B32A32_UINT:
    case VK_FORMAT_R32G32B32A32_SINT: return 16;
    default: return 0;
    }
}

static VkFormat view_format(VkFormat format, bool srgb, bool *ok) {
    *ok = true;
    if (format == VK_FORMAT_R8G8B8A8_UNORM || format == VK_FORMAT_R8G8B8A8_SRGB)
        return srgb ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM;
    if (format == VK_FORMAT_B8G8R8A8_UNORM || format == VK_FORMAT_B8G8R8A8_SRGB)
        return srgb ? VK_FORMAT_B8G8R8A8_SRGB : VK_FORMAT_B8G8R8A8_UNORM;
    if (srgb) *ok = false;
    return format;
}

static bool format_supports_target(VkFormat format, uint32_t levels) {
    VkImageUsageFlags required = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                                 VK_IMAGE_USAGE_SAMPLED_BIT |
                                 VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                                 VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (levels > 1) required |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    if (vk_usage_supported(format, required) != required) return false;
    if (levels > 1) {
        VkFormatFeatureFlags features = vk_format_features(format);
        if (!(features & VK_FORMAT_FEATURE_BLIT_SRC_BIT) ||
            !(features & VK_FORMAT_FEATURE_BLIT_DST_BIT))
            return false;
    }
    return true;
}

static void release_target(TexBackend *backend, VmaAllocation memory) {
    if (!backend || !backend->image) return;
    vk_views_forget(backend);
    vk_defer_image(backend->image, memory);
    memset(backend, 0, sizeof *backend);
}

static void reshade_release(bool wait_for_gpu) {
    bool have_objects = g_reshade.pass_count || g_reshade.texture_count ||
                        g_reshade.backbuffers[0].allocated ||
                        g_reshade.backbuffers[1].allocated;
    if (wait_for_gpu && have_objects && g_vk.dev)
        (void)vkDeviceWaitIdle(g_vk.dev);

    for (size_t i = 0; i < g_reshade.pass_count; ++i) {
        ReshadePass *pass = &g_reshade.passes[i];
        if (pass->pipeline) vkDestroyPipeline(g_vk.dev, pass->pipeline, NULL);
        if (pass->layout) vkDestroyPipelineLayout(g_vk.dev, pass->layout, NULL);
        for (int s = 0; s < 3; ++s)
            if (pass->set_layouts[s])
                vkDestroyDescriptorSetLayout(g_vk.dev, pass->set_layouts[s], NULL);
        if (pass->vertex) vkDestroyShaderModule(g_vk.dev, pass->vertex, NULL);
        if (pass->fragment) vkDestroyShaderModule(g_vk.dev, pass->fragment, NULL);
        for (size_t j = 0; j < pass->sampler_count; ++j)
            if (pass->samplers[j].sampler)
                vkDestroySampler(g_vk.dev, pass->samplers[j].sampler, NULL);
    }

    for (size_t i = 0; i < g_reshade.texture_count; ++i)
        if (g_reshade.textures[i].allocated)
            release_target(&g_reshade.textures[i].backend, g_reshade.textures[i].memory);
    for (int i = 0; i < 2; ++i)
        if (g_reshade.backbuffers[i].allocated)
            release_target(&g_reshade.backbuffers[i].backend, g_reshade.backbuffers[i].memory);
    free(g_reshade.uniform_data);
    memset(&g_reshade, 0, sizeof g_reshade);
}

static bool create_target(TexBackend *backend, VmaAllocation *memory,
                          uint32_t width, uint32_t height, uint32_t levels,
                          VkFormat format, uint64_t *estimated_bytes,
                          char *reason, size_t reason_capacity) {
    if (!backend || !memory || !width || !height || !levels ||
        width > g_vk.props.limits.maxImageDimension2D ||
        height > g_vk.props.limits.maxImageDimension2D || levels > 16) {
        snprintf(reason, reason_capacity, "invalid or oversized ReShade render target dimensions");
        return false;
    }
    if (!format_supports_target(format, levels)) {
        snprintf(reason, reason_capacity, "Vulkan format %d lacks required render-target/sampling features", format);
        return false;
    }
    uint32_t bpp = format_bytes(format);
    if (!bpp) {
        snprintf(reason, reason_capacity, "unsupported ReShade render-target format %d", format);
        return false;
    }
    uint64_t pixels = (uint64_t)width * height;
    uint64_t mip_factor = levels > 1 ? 2ull : 1ull;
    uint64_t bytes = pixels * bpp * mip_factor;
    if (bytes > RESHADE_MAX_TARGET_BYTES ||
        *estimated_bytes > RESHADE_MAX_TARGET_BYTES - bytes) {
        snprintf(reason, reason_capacity, "ReShade render targets exceed the %llu MB safety budget",
                 (unsigned long long)(RESHADE_MAX_TARGET_BYTES >> 20));
        return false;
    }

    VkImageUsageFlags usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                              VK_IMAGE_USAGE_SAMPLED_BIT |
                              VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                              VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    VkImageCreateInfo image_info = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = format,
        .extent = {width, height, 1},
        .mipLevels = levels,
        .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = usage,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED
    };
    VkImage image = VK_NULL_HANDLE;
    VmaAllocation allocation = VK_NULL_HANDLE;
    VkResult result = vk_create_image(&image_info, &image, &allocation);
    if (result != VK_SUCCESS) {
        snprintf(reason, reason_capacity, "could not allocate ReShade target %ux%u (%d)", width, height, result);
        return false;
    }

    memset(backend, 0, sizeof *backend);
    backend->image = image;
    backend->mem = allocation;
    backend->format = format;
    backend->base_type = VK_IMAGE_VIEW_TYPE_2D;
    backend->width = width;
    backend->height = height;
    backend->depth = 1;
    backend->layers = 1;
    backend->levels = levels;
    backend->samples = 1;
    backend->aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    backend->gpu_owned = true;
    backend->uploaded = true;
    *memory = allocation;

    VkCommandBuffer cb = vk_cmd();
    vk_image_init_layout(cb, image, VK_IMAGE_ASPECT_COLOR_BIT);
    VkClearColorValue zero = {{0.0f, 0.0f, 0.0f, 0.0f}};
    VkImageSubresourceRange range = {VK_IMAGE_ASPECT_COLOR_BIT, 0, levels, 0, 1};
    vkCmdClearColorImage(cb, image, VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &range);
    vk_full_barrier(cb);
    *estimated_bytes += bytes;
    return true;
}

static VkSamplerAddressMode address_mode(int32_t mode, bool *ok) {
    switch (mode) {
    case 1: return VK_SAMPLER_ADDRESS_MODE_REPEAT;
    case 2: return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
    case 3: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    case 4: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    default: *ok = false; return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    }
}

static VkSampler create_reshade_sampler(const MhguReshadeFxSamplerInfo *info, uint32_t levels) {
    if (!info) return VK_NULL_HANDLE;
    bool ok = true;
    VkSamplerAddressMode u = address_mode(info->address_u, &ok);
    VkSamplerAddressMode v = address_mode(info->address_v, &ok);
    VkSamplerAddressMode w = address_mode(info->address_w, &ok);
    if (!ok) return VK_NULL_HANDLE;
    uint32_t filter = (uint32_t)info->filter;
    float max_lod = levels ? (float)(levels - 1) : 0.0f;
    if (isfinite(info->max_lod) && info->max_lod >= 0.0f && info->max_lod < max_lod)
        max_lod = info->max_lod;
    float min_lod = isfinite(info->min_lod) && info->min_lod > 0.0f ? info->min_lod : 0.0f;
    if (min_lod > max_lod) min_lod = max_lod;
    VkSamplerCreateInfo ci = {
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = (filter & 0x04u) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST,
        .minFilter = (filter & 0x10u) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST,
        .mipmapMode = (filter & 0x01u) ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST,
        .addressModeU = u, .addressModeV = v, .addressModeW = w,
        .mipLodBias = info->lod_bias,
        .anisotropyEnable = VK_FALSE,
        .compareEnable = VK_FALSE,
        .minLod = min_lod,
        .maxLod = max_lod,
        .borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK,
        .unnormalizedCoordinates = VK_FALSE
    };
    VkSampler sampler = VK_NULL_HANDLE;
    if (vkCreateSampler(g_vk.dev, &ci, NULL, &sampler) != VK_SUCCESS) return VK_NULL_HANDLE;
    return sampler;
}

static bool add_reflected_bindings(VkBindingInfo *all, int *all_count,
                                   const uint32_t *spv, size_t words) {
    VkBindingInfo current[RESHADE_MAX_BINDINGS];
    int count = vk_reflect(spv, words, current, RESHADE_MAX_BINDINGS);
    if (count < 0 || count > RESHADE_MAX_BINDINGS) return false;
    for (int i = 0; i < count; ++i) {
        const VkBindingInfo item = current[i];
        if (item.set > 2) return false;
        if (item.set == 0 && (item.type != VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER || item.binding != 0))
            return false;
        if (item.set == 1 && item.type != VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER)
            return false;
        if (item.set == 2) continue; /* storage is rejected by pass metadata before pipeline creation */
        bool found = false;
        for (int j = 0; j < *all_count; ++j) {
            if (all[j].set != item.set || all[j].binding != item.binding) continue;
            if (all[j].type != item.type) return false;
            found = true;
            break;
        }
        if (!found) {
            if (*all_count >= RESHADE_MAX_BINDINGS) return false;
            all[(*all_count)++] = item;
        }
    }
    return true;
}

static bool has_binding(const VkBindingInfo *bindings, int count, uint32_t set, uint32_t binding) {
    for (int i = 0; i < count; ++i)
        if (bindings[i].set == set && bindings[i].binding == binding) return true;
    return false;
}

static bool compile_entry_point(const MhguReshadeFx *effect, const char *name,
                                VkShaderModule *module, uint32_t **words_out,
                                size_t *word_count_out, char *error, size_t error_capacity) {
    size_t required = 0;
    int result = mhgu_reshade_fx_get_spirv(effect, name, NULL, 0, &required, error, error_capacity);
    if (result != 0 || !required || required > RESHADE_MAX_SPIRV_BYTES / sizeof(uint32_t))
        return false;
    uint32_t *words = malloc(required * sizeof(uint32_t));
    if (!words) return false;
    result = mhgu_reshade_fx_get_spirv(effect, name, words, required, &required, error, error_capacity);
    if (result != 0) { free(words); return false; }
    VkShaderModule shader = vk_module(words, required);
    if (!shader) { free(words); return false; }
    *module = shader;
    *words_out = words;
    *word_count_out = required;
    return true;
}

static bool create_set_layout(const VkBindingInfo *bindings, int binding_count,
                              uint32_t set, VkDescriptorSetLayout *layout) {
    VkDescriptorSetLayoutBinding layout_bindings[RESHADE_MAX_BINDINGS];
    uint32_t count = 0;
    for (int i = 0; i < binding_count; ++i) {
        if (bindings[i].set != set) continue;
        if (count >= RESHADE_MAX_BINDINGS) return false;
        layout_bindings[count++] = (VkDescriptorSetLayoutBinding){
            .binding = bindings[i].binding,
            .descriptorType = bindings[i].type,
            .descriptorCount = 1,
            .stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT
        };
    }
    VkDescriptorSetLayoutCreateInfo info = {
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = count,
        .pBindings = layout_bindings
    };
    return vkCreateDescriptorSetLayout(g_vk.dev, &info, NULL, layout) == VK_SUCCESS;
}

static bool load_effect_textures(const MhguReshadeFx *effect, TexBackend *input,
                                 char *reason, size_t reason_capacity) {
    size_t count = mhgu_reshade_fx_texture_count(effect);
    if (count > RESHADE_MAX_TEXTURES) {
        snprintf(reason, reason_capacity, "effect declares too many textures (%zu)", count);
        return false;
    }
    g_reshade.texture_count = count;
    uint64_t estimated = 0;
    uint32_t max_dimension = g_vk.props.limits.maxImageDimension2D;
    for (size_t i = 0; i < count; ++i) {
        ReshadeTexture *texture = &g_reshade.textures[i];
        if (!mhgu_reshade_fx_get_texture(effect, i, &texture->info)) {
            snprintf(reason, reason_capacity, "could not read texture metadata %zu", i);
            return false;
        }
        if (!texture->info.render_target || backbuffer_semantic(&texture->info)) continue;
        if (texture->info.storage_access || texture->info.type != 2) {
            snprintf(reason, reason_capacity, "render target '%s' is not a supported 2D color texture",
                     texture->info.name);
            return false;
        }
        uint32_t width = texture->info.width ? texture->info.width : input->width;
        uint32_t height = texture->info.height ? texture->info.height : input->height;
        uint32_t levels = texture->info.levels ? texture->info.levels : 1;
        VkFormat format = reshade_vk_format(texture->info.format);
        if (format == VK_FORMAT_UNDEFINED) {
            snprintf(reason, reason_capacity, "texture '%s' uses unsupported DXGI format %d",
                     texture->info.name, texture->info.format);
            return false;
        }
        if (!width || !height || width > max_dimension || height > max_dimension) {
            snprintf(reason, reason_capacity, "texture '%s' dimensions exceed Vulkan device limits",
                     texture->info.name);
            return false;
        }
        uint32_t max_levels = 1, dimension = width > height ? width : height;
        while (dimension > 1) { dimension >>= 1; max_levels++; }
        if (levels > max_levels) {
            snprintf(reason, reason_capacity, "texture '%s' requests too many mip levels", texture->info.name);
            return false;
        }
        if (!create_target(&texture->backend, &texture->memory, width, height, levels,
                           format, &estimated, reason, reason_capacity))
            return false;
        texture->allocated = true;
    }

    VkFormat backbuffer_format = input->format;
    if (!format_supports_target(backbuffer_format, 1))
        backbuffer_format = VK_FORMAT_R8G8B8A8_UNORM;
    if (!format_supports_target(backbuffer_format, 1)) {
        snprintf(reason, reason_capacity, "no supported color format for ReShade's internal backbuffer");
        return false;
    }
    g_reshade.backbuffer_format = backbuffer_format;
    for (int i = 0; i < 2; ++i) {
        ReshadeBackbuffer *backbuffer = &g_reshade.backbuffers[i];
        if (!create_target(&backbuffer->backend, &backbuffer->memory,
                           input->width, input->height, 1, backbuffer_format,
                           &estimated, reason, reason_capacity))
            return false;
        backbuffer->allocated = true;
    }
    g_reshade.estimated_target_bytes = estimated;
    return true;
}

static bool resolve_sampler_texture(const char *texture_name, int32_t *texture_index,
                                    uint32_t *levels, bool *is_backbuffer,
                                    char *reason, size_t reason_capacity) {
    int index = find_texture_index(texture_name);
    if (index < 0) {
        snprintf(reason, reason_capacity, "sampler references unknown texture '%s'", texture_name);
        return false;
    }
    ReshadeTexture *texture = &g_reshade.textures[index];
    if (backbuffer_semantic(&texture->info)) {
        if (texture->info.type != 2 || texture->info.storage_access) {
            snprintf(reason, reason_capacity, "COLOR/BackBuffer '%s' has an unsupported texture type",
                     texture_name);
            return false;
        }
        *texture_index = -1;
        *levels = 1;
        *is_backbuffer = true;
        return true;
    }
    if (!texture->info.render_target || !texture->allocated || !texture->backend.image ||
        texture->info.storage_access || texture->info.type != 2) {
        snprintf(reason, reason_capacity, "sampler '%s' references an external or unsupported texture",
                 texture_name);
        return false;
    }
    *texture_index = index;
    *levels = texture->backend.levels;
    *is_backbuffer = false;
    return true;
}

static bool build_pass_sampler_bindings(const MhguReshadeFx *effect,
                                        size_t technique_index, size_t pass_index,
                                        ReshadePass *pass,
                                        char *reason, size_t reason_capacity) {
    size_t sampler_count = mhgu_reshade_fx_pass_sampler_binding_count(effect, technique_index, pass_index);
    size_t texture_count = mhgu_reshade_fx_pass_texture_binding_count(effect, technique_index, pass_index);
    if (sampler_count != texture_count || sampler_count > RESHADE_MAX_SAMPLERS) {
        snprintf(reason, reason_capacity, "pass has unsupported separate sampler/image bindings");
        return false;
    }
    pass->sampler_count = 0;
    for (size_t i = 0; i < sampler_count; ++i) {
        MhguReshadeFxBindingInfo sampler_binding = {0}, texture_binding = {0};
        if (!mhgu_reshade_fx_get_pass_sampler_binding(effect, technique_index, pass_index, i, &sampler_binding) ||
            !mhgu_reshade_fx_get_pass_texture_binding(effect, technique_index, pass_index, i, &texture_binding)) {
            snprintf(reason, reason_capacity, "could not read pass sampler/texture binding metadata");
            return false;
        }
        if (sampler_binding.index != texture_binding.index ||
            sampler_binding.binding != texture_binding.binding ||
            sampler_binding.binding >= RESHADE_MAX_BINDINGS) {
            snprintf(reason, reason_capacity, "sampler and texture bindings are not a combined Vulkan descriptor");
            return false;
        }

        MhguReshadeFxSamplerInfo sampler_info = {0};
        if (!mhgu_reshade_fx_get_sampler(effect, sampler_binding.index, &sampler_info)) {
            snprintf(reason, reason_capacity, "pass references an invalid sampler index");
            return false;
        }

        ReshadeSampler *sampler = &pass->samplers[pass->sampler_count];
        uint32_t source_levels = 1;
        bool is_backbuffer = false;
        if (!resolve_sampler_texture(sampler_info.texture_name, &sampler->texture_index,
                                     &source_levels, &is_backbuffer, reason, reason_capacity))
            return false;
        sampler->binding = sampler_binding.binding;
        sampler->srgb = sampler_info.srgb != 0;
        VkFormat source_format = is_backbuffer ? g_reshade.backbuffer_format
                                               : g_reshade.textures[sampler->texture_index].backend.format;
        bool view_ok = true;
        (void)view_format(source_format, sampler->srgb, &view_ok);
        if (!view_ok) {
            snprintf(reason, reason_capacity, "sampler '%s' requests an unavailable sRGB view",
                     sampler_info.name);
            return false;
        }
        sampler->sampler = create_reshade_sampler(&sampler_info, source_levels);
        if (!sampler->sampler) {
            snprintf(reason, reason_capacity, "could not create sampler '%s'", sampler_info.name);
            return false;
        }
        pass->sampler_count++;
    }
    return true;
}

static bool build_graphics_pass(const MhguReshadeFx *effect,
                                size_t technique_index, size_t pass_index,
                                const MhguReshadeFxPassInfo *info,
                                ReshadePass *pass,
                                char *reason, size_t reason_capacity) {
    memset(pass, 0, sizeof *pass);
    pass->output_texture = -1;
    if (!info->vertex_entry[0] || !info->pixel_entry[0] || info->compute_entry[0]) {
        snprintf(reason, reason_capacity, "only vertex + pixel graphics passes are supported");
        return false;
    }
    if (info->num_vertices != 3 || (info->topology != 4 && info->topology != 5)) {
        snprintf(reason, reason_capacity, "only three-vertex fullscreen triangle passes are supported");
        return false;
    }
    if (info->viewport_dispatch_z > 1) {
        snprintf(reason, reason_capacity, "custom dispatch dimensions are not supported");
        return false;
    }
    if (info->flags & (4u | 8u | 16u)) {
        snprintf(reason, reason_capacity, "sRGB output, blending, or stencil state is not supported");
        return false;
    }
    if (mhgu_reshade_fx_pass_storage_binding_count(effect, technique_index, pass_index) != 0) {
        snprintf(reason, reason_capacity, "storage image bindings require the storage/compute executor");
        return false;
    }
    for (size_t i = 0; i < MHGU_RESHADEFX_RENDER_TARGETS; ++i) {
        if (info->render_target_write_mask[i] != 0x0F) {
            snprintf(reason, reason_capacity, "partial render-target channel masks are not supported");
            return false;
        }
    }

    if (info->render_targets[0][0]) {
        int output = find_texture_index(info->render_targets[0]);
        if (output < 0 || !g_reshade.textures[output].allocated ||
            !g_reshade.textures[output].info.render_target) {
            snprintf(reason, reason_capacity, "pass output '%s' is not an allocated render target",
                     info->render_targets[0]);
            return false;
        }
        pass->output_texture = output;
    }
    for (size_t i = 1; i < MHGU_RESHADEFX_RENDER_TARGETS; ++i) {
        if (info->render_targets[i][0]) {
            snprintf(reason, reason_capacity, "multiple simultaneous render targets are not supported");
            return false;
        }
    }

    TexBackend *output_backend = pass->output_texture >= 0
        ? &g_reshade.textures[pass->output_texture].backend
        : &g_reshade.backbuffers[0].backend;
    if ((info->viewport_width && info->viewport_width != output_backend->width) ||
        (info->viewport_height && info->viewport_height != output_backend->height)) {
        snprintf(reason, reason_capacity, "pass viewport dimensions do not match its selected output target");
        return false;
    }

    pass->clear_output = (info->flags & 2u) != 0;
    pass->generate_mipmaps = (info->flags & 1u) != 0;
    if (pass->output_texture >= 0 && pass->generate_mipmaps &&
        g_reshade.textures[pass->output_texture].backend.levels > 1) {
        VkFormatFeatureFlags features = vk_format_features(g_reshade.textures[pass->output_texture].backend.format);
        if (!(features & VK_FORMAT_FEATURE_BLIT_SRC_BIT) ||
            !(features & VK_FORMAT_FEATURE_BLIT_DST_BIT)) {
            snprintf(reason, reason_capacity, "render target '%s' cannot generate mipmaps on this GPU",
                     info->render_targets[0]);
            return false;
        }
    }

    if (!build_pass_sampler_bindings(effect, technique_index, pass_index, pass,
                                     reason, reason_capacity))
        return false;

    char diagnostic[4096] = {0};
    uint32_t *vs_words = NULL, *fs_words = NULL;
    size_t vs_count = 0, fs_count = 0;
    if (!compile_entry_point(effect, info->vertex_entry, &pass->vertex,
                             &vs_words, &vs_count, diagnostic, sizeof diagnostic)) {
        snprintf(reason, reason_capacity, "vertex SPIR-V: %.3000s",
                 diagnostic[0] ? diagnostic : "compile/module creation failed");
        free(vs_words); free(fs_words);
        return false;
    }
    if (!compile_entry_point(effect, info->pixel_entry, &pass->fragment,
                             &fs_words, &fs_count, diagnostic, sizeof diagnostic)) {
        snprintf(reason, reason_capacity, "pixel SPIR-V: %.3000s",
                 diagnostic[0] ? diagnostic : "compile/module creation failed");
        free(vs_words); free(fs_words);
        return false;
    }

    VkBindingInfo bindings[RESHADE_MAX_BINDINGS];
    int binding_count = 0;
    bool reflected = add_reflected_bindings(bindings, &binding_count, vs_words, vs_count) &&
                     add_reflected_bindings(bindings, &binding_count, fs_words, fs_count);
    free(vs_words);
    free(fs_words);
    if (!reflected) {
        snprintf(reason, reason_capacity, "SPIR-V reflection found unsupported descriptor sets or resource types");
        return false;
    }

    /* Keep only pass-local sampled-image bindings. The compiler assigns unique,
       non-overlapping indices to module-global samplers not used by this entry point. */
    int kept_bindings = 0;
    for (int i = 0; i < binding_count; ++i) {
        bool keep = bindings[i].set == 0;
        if (bindings[i].set == 1) {
            for (size_t j = 0; j < pass->sampler_count; ++j)
                if (pass->samplers[j].binding == bindings[i].binding) { keep = true; break; }
        }
        if (keep) bindings[kept_bindings++] = bindings[i];
    }
    binding_count = kept_bindings;

    size_t reflected_sampled = 0;
    for (int i = 0; i < binding_count; ++i)
        if (bindings[i].set == 1) reflected_sampled++;
    if (reflected_sampled != pass->sampler_count) {
        snprintf(reason, reason_capacity, "SPIR-V sampled-image binding count (%zu) differs from pass metadata (%zu)",
                 reflected_sampled, pass->sampler_count);
        return false;
    }

    pass->uses_uniforms = has_binding(bindings, binding_count, 0, 0);
    if (pass->uses_uniforms && !g_reshade.uniform_size) {
        snprintf(reason, reason_capacity, "SPIR-V uses a uniform block but the effect has no host uniform storage");
        return false;
    }
    if (g_reshade.uniform_size > g_vk.props.limits.maxUniformBufferRange) {
        snprintf(reason, reason_capacity, "uniform block exceeds Vulkan maxUniformBufferRange");
        return false;
    }
    size_t reflected_sampled = 0;
    for (int i = 0; i < binding_count; ++i)
        if (bindings[i].set == 1) reflected_sampled++;
    if (reflected_sampled != pass->sampler_count) {
        snprintf(reason, reason_capacity, "SPIR-V sampled-image binding count (%zu) differs from pass metadata (%zu)",
                 reflected_sampled, pass->sampler_count);
        return false;
    }
    for (size_t i = 0; i < pass->sampler_count; ++i) {
        if (!has_binding(bindings, binding_count, 1, pass->samplers[i].binding)) {
            snprintf(reason, reason_capacity, "SPIR-V is missing sampled-image binding %u",
                     pass->samplers[i].binding);
            return false;
        }
        for (size_t j = 0; j < i; ++j)
            if (pass->samplers[j].binding == pass->samplers[i].binding) {
                snprintf(reason, reason_capacity, "duplicate sampled-image binding %u",
                         pass->samplers[i].binding);
                return false;
            }
    }

    for (int set = 0; set < 3; ++set) {
        if (!create_set_layout(bindings, binding_count, (uint32_t)set, &pass->set_layouts[set])) {
            snprintf(reason, reason_capacity, "vkCreateDescriptorSetLayout failed for set %d", set);
            return false;
        }
    }
    VkPipelineLayoutCreateInfo layout_info = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = 3,
        .pSetLayouts = pass->set_layouts
    };
    if (vkCreatePipelineLayout(g_vk.dev, &layout_info, NULL, &pass->layout) != VK_SUCCESS) {
        snprintf(reason, reason_capacity, "vkCreatePipelineLayout failed");
        return false;
    }

    VkFormat output_format = pass->output_texture >= 0
        ? g_reshade.textures[pass->output_texture].backend.format
        : g_reshade.backbuffer_format;
    pass->render_pass = vk_render_pass(&output_format, 1, VK_FORMAT_UNDEFINED, 1);

    VkPipelineShaderStageCreateInfo stages[2] = {
        {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT,
         .module = pass->vertex, .pName = info->vertex_entry},
        {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
         .module = pass->fragment, .pName = info->pixel_entry}
    };
    VkPipelineVertexInputStateCreateInfo vertex_input = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO
    };
    pass->topology = info->topology == 5
        ? VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineInputAssemblyStateCreateInfo input_assembly = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        .topology = pass->topology
    };
    VkPipelineViewportStateCreateInfo viewport = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
        .viewportCount = 1, .scissorCount = 1
    };
    VkPipelineRasterizationStateCreateInfo raster = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .polygonMode = VK_POLYGON_MODE_FILL, .cullMode = VK_CULL_MODE_NONE,
        .frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE, .lineWidth = 1.0f
    };
    VkPipelineMultisampleStateCreateInfo multisample = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
        .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT
    };
    VkPipelineColorBlendAttachmentState blend_attachment = {
        .blendEnable = VK_FALSE, .colorWriteMask = 0x0F
    };
    VkPipelineColorBlendStateCreateInfo blend = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
        .attachmentCount = 1, .pAttachments = &blend_attachment
    };
    VkDynamicState dynamic_states[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
        .dynamicStateCount = 2, .pDynamicStates = dynamic_states
    };
    VkPipelineDepthStencilStateCreateInfo depth_stencil = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO
    };
    VkGraphicsPipelineCreateInfo pipeline_info = {
        .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
        .stageCount = 2, .pStages = stages,
        .pVertexInputState = &vertex_input, .pInputAssemblyState = &input_assembly,
        .pViewportState = &viewport, .pRasterizationState = &raster,
        .pMultisampleState = &multisample, .pDepthStencilState = &depth_stencil,
        .pColorBlendState = &blend, .pDynamicState = &dynamic,
        .layout = pass->layout, .renderPass = pass->render_pass, .subpass = 0
    };
    VkResult result = vkCreateGraphicsPipelines(g_vk.dev, g_vk.pcache, 1, &pipeline_info, NULL, &pass->pipeline);
    if (result != VK_SUCCESS) {
        snprintf(reason, reason_capacity, "vkCreateGraphicsPipelines failed: %d", result);
        return false;
    }
    pass->vertex_count = info->num_vertices;
    return true;
}

static bool compile_effect_runtime(const char *source_path, const char *root,
                                   TexBackend *input, char *reason, size_t reason_capacity) {
    const char *include_paths[1] = {root};
    char diagnostic[4096] = {0};
    MhguReshadeFx *effect = mhgu_reshade_fx_compile_file(source_path, input->width, input->height,
                                                         include_paths, 1, diagnostic, sizeof diagnostic);
    if (!effect) {
        snprintf(reason, reason_capacity, "FX compiler: %.3800s",
                 diagnostic[0] ? diagnostic : "unknown compiler error");
        return false;
    }

    bool ok = false;
    size_t texture_count = mhgu_reshade_fx_texture_count(effect);
    if (texture_count > RESHADE_MAX_TEXTURES) {
        snprintf(reason, reason_capacity, "effect declares too many textures (%zu)", texture_count);
        goto done;
    }

    size_t uniform_size = 0;
    if (mhgu_reshade_fx_copy_uniform_storage(effect, NULL, 0, &uniform_size) != 0 ||
        uniform_size > RESHADE_MAX_UNIFORM_BYTES) {
        snprintf(reason, reason_capacity, "effect uniform block is invalid or too large");
        goto done;
    }
    if (uniform_size) {
        g_reshade.uniform_data = malloc(uniform_size);
        if (!g_reshade.uniform_data ||
            mhgu_reshade_fx_copy_uniform_storage(effect, g_reshade.uniform_data,
                                                 uniform_size, &uniform_size) != 0) {
            snprintf(reason, reason_capacity, "could not copy initial ReShade uniform values");
            goto done;
        }
        g_reshade.uniform_size = uniform_size;
    }

    if (!load_effect_textures(effect, input, reason, reason_capacity))
        goto done;

    size_t techniques = mhgu_reshade_fx_technique_count(effect);
    if (!techniques) {
        snprintf(reason, reason_capacity, "effect contains no techniques");
        goto done;
    }
    size_t total_passes = 0;
    for (size_t t = 0; t < techniques; ++t) {
        MhguReshadeFxTechniqueInfo technique = {0};
        if (!mhgu_reshade_fx_get_technique(effect, t, &technique)) {
            snprintf(reason, reason_capacity, "could not read technique %zu", t);
            goto done;
        }
        if (technique.pass_count > RESHADE_MAX_PASSES - total_passes) {
            snprintf(reason, reason_capacity, "effect exceeds the %u-pass safety limit",
                     RESHADE_MAX_PASSES);
            goto done;
        }
        total_passes += technique.pass_count;
    }
    if (!total_passes) {
        snprintf(reason, reason_capacity, "effect has no executable passes");
        goto done;
    }

    for (size_t t = 0; t < techniques; ++t) {
        MhguReshadeFxTechniqueInfo technique = {0};
        if (!mhgu_reshade_fx_get_technique(effect, t, &technique)) {
            snprintf(reason, reason_capacity, "could not read technique %zu", t);
            goto done;
        }
        for (size_t p = 0; p < technique.pass_count; ++p) {
            MhguReshadeFxPassInfo pass_info = {0};
            if (!mhgu_reshade_fx_get_pass(effect, t, p, &pass_info)) {
                snprintf(reason, reason_capacity, "could not read pass %zu of technique '%s'", p, technique.name);
                goto done;
            }
            ReshadePass *runtime_pass = &g_reshade.passes[g_reshade.pass_count++];
            if (!build_graphics_pass(effect, t, p, &pass_info,
                                     runtime_pass, reason, reason_capacity))
                goto done;
        }
    }
    ok = true;

done:
    mhgu_reshade_fx_destroy(effect);
    return ok;
}

void vk_reshade_poll(TexBackend *input) {
    if (!g_vk.dev || !input || !input->image) return;

    const char *home = getenv("MHGU_HOME");
    char root[1024], active_system[32] = {0}, kind[32] = {0};
    char effect_name[512] = {0}, preset_name[512] = {0}, format[32] = {0};
    int rn;
    if (home && *home)
        rn = snprintf(root, sizeof root, "%s/shaders", home);
    else
        rn = snprintf(root, sizeof root, "shaders");
    if (rn <= 0 || (size_t)rn >= sizeof root) return;

    (void)read_marker(root, "active_system.txt", active_system, sizeof active_system);
    (void)read_marker(root, "active_reshade_kind.txt", kind, sizeof kind);
    (void)read_marker(root, "reshade_active.txt", effect_name, sizeof effect_name);
    (void)read_marker(root, "active_preset.txt", preset_name, sizeof preset_name);
    if (!active_system[0]) {
        (void)read_marker(root, "format.txt", format, sizeof format);
        if (same_text_ci(format, "reshade")) strcpy(active_system, "reshade");
        else strcpy(active_system, "builtin");
    }
    if (!kind[0]) strcpy(kind, effect_name[0] ? "effect" : preset_name[0] ? "preset" : "");

    char relative[512] = {0}, source_path[1600] = {0};
    bool valid_name = same_text_ci(active_system, "reshade") &&
                      same_text_ci(kind, "effect") &&
                      safe_fx_relative(effect_name, relative, sizeof relative);
    struct stat st = {0};
    bool source_ok = false;
    if (valid_name) {
        int n = snprintf(source_path, sizeof source_path, "%s/%s", root, relative);
        source_ok = n > 0 && (size_t)n < sizeof source_path &&
                    stat(source_path, &st) == 0 && st.st_size > 0 &&
                    (uint64_t)st.st_size <= RESHADE_MAX_EFFECT_BYTES;
    }

    uint64_t key = 14695981039346656037ull;
    key = reshade_hash_string(key, active_system);
    key = reshade_hash_string(key, kind);
    key = reshade_hash_string(key, effect_name);
    key = reshade_hash_string(key, preset_name);
    key = reshade_hash_string(key, relative);
    key = reshade_hash_bytes(key, &input->width, sizeof input->width);
    key = reshade_hash_bytes(key, &input->height, sizeof input->height);
    key = reshade_hash_bytes(key, &input->format, sizeof input->format);
    bool hdr_output = vk_window_hdr();
    bool framegen_output = vk_framegen_enabled();
    key = reshade_hash_bytes(key, &hdr_output, sizeof hdr_output);
    key = reshade_hash_bytes(key, &framegen_output, sizeof framegen_output);
    key = reshade_hash_bytes(key, &source_ok, sizeof source_ok);
    if (source_ok) {
        key = reshade_hash_bytes(key, &st.st_size, sizeof st.st_size);
        key = reshade_hash_bytes(key, &st.st_mtime, sizeof st.st_mtime);
        key = reshade_hash_bytes(key, &st.st_ctime, sizeof st.st_ctime);
        key = reshade_hash_bytes(key, &st.st_ino, sizeof st.st_ino);
    }
    if (g_reshade.key_valid && g_reshade.key == key) return;

    bool had_runtime = g_reshade.ready || g_reshade.pass_count ||
                       g_reshade.backbuffers[0].allocated || g_reshade.backbuffers[1].allocated ||
                       g_reshade.texture_count;
    reshade_release(had_runtime);
    g_reshade.key = key;
    g_reshade.key_valid = true;

    if (!same_text_ci(active_system, "reshade")) return;
    if (hdr_output) {
        LOG("[shader][reshade] HDR10 presentation is not supported by this FX executor; keeping stock HDR output\n");
        return;
    }
    if (framegen_output) {
        LOG("[shader][reshade] frame generation is enabled; keeping stock presentation\n");
        return;
    }
    if (same_text_ci(kind, "preset")) {
        LOG("[shader][reshade] preset '%s' is parsed by the UI, but preset technique selection is not yet wired to Vulkan; keeping stock image\n",
            preset_name);
        return;
    }
    if (!valid_name || !source_ok) {
        LOG("[shader][reshade] selected .fx file is missing, invalid, or exceeds %u MB; keeping stock image\n",
            (unsigned)(RESHADE_MAX_EFFECT_BYTES >> 20));
        return;
    }

    char reason[4096] = {0};
    if (!compile_effect_runtime(source_path, root, input, reason, sizeof reason)) {
        LOG("[shader][reshade] %s: %s; using stock presentation instead\n",
            relative, reason[0] ? reason : "unsupported effect");
        reshade_release(false);
        g_reshade.key = key;
        g_reshade.key_valid = true;
        return;
    }

    snprintf(g_reshade.effect_path, sizeof g_reshade.effect_path, "%s", relative);
    g_reshade.ready = true;
    LOG("[shader][reshade] Vulkan multipass effect ready: %s (%zu pass(es), %zu texture(s), %llu KB targets)\n",
        relative, g_reshade.pass_count, g_reshade.texture_count,
        (unsigned long long)(g_reshade.estimated_target_bytes >> 10));
}

static TexBackend *pass_output_target(const ReshadePass *pass, int current_backbuffer,
                                      int *next_backbuffer) {
    if (pass->output_texture >= 0) {
        *next_backbuffer = current_backbuffer;
        return &g_reshade.textures[pass->output_texture].backend;
    }
    int output = current_backbuffer == 0 ? 1 : 0;
    *next_backbuffer = output;
    return &g_reshade.backbuffers[output].backend;
}

static TexBackend *sampler_source(const ReshadeSampler *sampler,
                                  TexBackend *current_color) {
    if (sampler->texture_index < 0) return current_color;
    if ((size_t)sampler->texture_index >= g_reshade.texture_count) return NULL;
    ReshadeTexture *texture = &g_reshade.textures[sampler->texture_index];
    return texture->allocated ? &texture->backend : NULL;
}

static bool generate_target_mipmaps(VkCommandBuffer cb, TexBackend *target) {
    if (!target || !target->image || target->levels <= 1) return true;
    VkFormatFeatureFlags features = vk_format_features(target->format);
    VkFilter filter = (features & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT)
        ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    vk_full_barrier(cb);
    for (uint32_t level = 1; level < target->levels; ++level) {
        int32_t src_w = (int32_t)(target->width >> (level - 1));
        int32_t src_h = (int32_t)(target->height >> (level - 1));
        int32_t dst_w = (int32_t)(target->width >> level);
        int32_t dst_h = (int32_t)(target->height >> level);
        if (src_w < 1) src_w = 1;
        if (src_h < 1) src_h = 1;
        if (dst_w < 1) dst_w = 1;
        if (dst_h < 1) dst_h = 1;
        VkImageBlit blit = {
            .srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level - 1, 0, 1},
            .srcOffsets = {{0, 0, 0}, {src_w, src_h, 1}},
            .dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, 1},
            .dstOffsets = {{0, 0, 0}, {dst_w, dst_h, 1}}
        };
        vkCmdBlitImage(cb, target->image, VK_IMAGE_LAYOUT_GENERAL,
                       target->image, VK_IMAGE_LAYOUT_GENERAL, 1, &blit, filter);
        vk_full_barrier(cb);
    }
    return true;
}

static bool execute_pass(VkCommandBuffer cb, ReshadePass *pass,
                         TexBackend *current_color, int current_backbuffer,
                         TexBackend **next_color, int *next_backbuffer) {
    TexBackend *output = pass_output_target(pass, current_backbuffer, next_backbuffer);
    if (!output || !output->image || !pass->pipeline) return false;

    VkDescriptorSet sets[3] = {
        vk_alloc_set(pass->set_layouts[0]),
        vk_alloc_set(pass->set_layouts[1]),
        vk_alloc_set(pass->set_layouts[2])
    };
    VkWriteDescriptorSet writes[RESHADE_MAX_SAMPLERS + 1];
    VkDescriptorImageInfo image_infos[RESHADE_MAX_SAMPLERS];
    uint32_t write_count = 0;
    VkDescriptorBufferInfo uniform_info = {0};

    if (pass->uses_uniforms) {
        if (!g_reshade.uniform_data || !g_reshade.uniform_size) return false;
        uint64_t alignment = g_vk.props.limits.minUniformBufferOffsetAlignment;
        if (alignment < 16) alignment = 16;
        VkSpan uniform_span = vk_transient_copy(g_reshade.uniform_data, g_reshade.uniform_size, alignment);
        uniform_info = (VkDescriptorBufferInfo){
            .buffer = uniform_span.buf, .offset = uniform_span.off, .range = g_reshade.uniform_size
        };
        writes[write_count++] = (VkWriteDescriptorSet){
            .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet = sets[0], .dstBinding = 0,
            .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
            .pBufferInfo = &uniform_info
        };
    }

    static const VkComponentMapping identity = {0};
    for (size_t i = 0; i < pass->sampler_count; ++i) {
        ReshadeSampler *sampler = &pass->samplers[i];
        TexBackend *source = sampler_source(sampler, current_color);
        if (!source || !source->image || source == output) return false;
        bool view_ok = true;
        VkFormat fmt = view_format(source->format, sampler->srgb, &view_ok);
        if (!view_ok) return false;
        VkImageView view = vk_image_view(source, VK_IMAGE_VIEW_TYPE_2D, fmt,
                                         0, source->levels, 0, 1,
                                         identity, VK_IMAGE_ASPECT_COLOR_BIT);
        if (!view) return false;
        image_infos[i] = (VkDescriptorImageInfo){
            .sampler = sampler->sampler, .imageView = view,
            .imageLayout = VK_IMAGE_LAYOUT_GENERAL
        };
        writes[write_count++] = (VkWriteDescriptorSet){
            .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .dstSet = sets[1], .dstBinding = sampler->binding,
            .descriptorCount = 1,
            .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
            .pImageInfo = &image_infos[i]
        };
    }
    if (write_count) vkUpdateDescriptorSets(g_vk.dev, write_count, writes, 0, NULL);

    vk_full_barrier(cb);
    if (pass->clear_output) {
        VkClearColorValue zero = {{0.0f, 0.0f, 0.0f, 0.0f}};
        VkImageSubresourceRange range = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCmdClearColorImage(cb, output->image, VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &range);
        vk_full_barrier(cb);
    } else if (pass->output_texture < 0) {
        /* The default ReShade backbuffer is persistent. Preserve pixels a pass discards
           by copying the current COLOR input into the ping-pong output before drawing. */
        VkImageUsageFlags source_usage = vk_usage_supported(current_color->format, VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
        if (!(source_usage & VK_IMAGE_USAGE_TRANSFER_SRC_BIT)) return false;
        if (current_color->format == output->format) {
            VkImageCopy copy = {
                .srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                .dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                .extent = {output->width, output->height, 1}
            };
            vkCmdCopyImage(cb, current_color->image, VK_IMAGE_LAYOUT_GENERAL,
                           output->image, VK_IMAGE_LAYOUT_GENERAL, 1, &copy);
        } else {
            VkFormatFeatureFlags src_features = vk_format_features(current_color->format);
            VkFormatFeatureFlags dst_features = vk_format_features(output->format);
            if (!(src_features & VK_FORMAT_FEATURE_BLIT_SRC_BIT) ||
                !(dst_features & VK_FORMAT_FEATURE_BLIT_DST_BIT))
                return false;
            VkImageBlit blit = {
                .srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                .srcOffsets = {{0, 0, 0}, {(int32_t)current_color->width, (int32_t)current_color->height, 1}},
                .dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                .dstOffsets = {{0, 0, 0}, {(int32_t)output->width, (int32_t)output->height, 1}}
            };
            vkCmdBlitImage(cb, current_color->image, VK_IMAGE_LAYOUT_GENERAL,
                           output->image, VK_IMAGE_LAYOUT_GENERAL, 1, &blit, VK_FILTER_NEAREST);
        }
        vk_full_barrier(cb);
    }

    VkImageView output_view = vk_image_view(output, VK_IMAGE_VIEW_TYPE_2D,
                                            output->format, 0, 1, 0, 1,
                                            identity, VK_IMAGE_ASPECT_COLOR_BIT);
    if (!output_view) return false;
    VkFramebuffer framebuffer = vk_framebuffer(pass->render_pass, &output_view, 1,
                                                output->width, output->height);
    VkRenderPassBeginInfo begin = {
        .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
        .renderPass = pass->render_pass,
        .framebuffer = framebuffer,
        .renderArea = {{0, 0}, {output->width, output->height}}
    };
    vk_full_barrier(cb);
    vkCmdBeginRenderPass(cb, &begin, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pass->pipeline);
    vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pass->layout,
                            0, 3, sets, 0, NULL);
    VkViewport viewport = {0.0f, 0.0f, (float)output->width, (float)output->height, 0.0f, 1.0f};
    VkRect2D scissor = {{0, 0}, {output->width, output->height}};
    vkCmdSetViewport(cb, 0, 1, &viewport);
    vkCmdSetScissor(cb, 0, 1, &scissor);
    vkCmdDraw(cb, pass->vertex_count, 1, 0, 0);
    vkCmdEndRenderPass(cb);
    vk_full_barrier(cb);

    if (pass->generate_mipmaps && output->levels > 1 &&
        !generate_target_mipmaps(cb, output))
        return false;

    *next_color = pass->output_texture >= 0 ? current_color : output;
    return true;
}

static bool g_reshade_output_active;

bool vk_reshade_output_active(void) {
    return g_reshade_output_active;
}

TexBackend *vk_reshade_execute(VkCommandBuffer cb, TexBackend *input) {
    g_reshade_output_active = false;
    if (!g_reshade.ready || !g_reshade.pass_count || !cb || !input || !input->image ||
        input->aspect != VK_IMAGE_ASPECT_COLOR_BIT || vk_framegen_enabled())
        return input;

    TexBackend *current_color = input;
    int current_backbuffer = -1;
    for (size_t i = 0; i < g_reshade.pass_count; ++i) {
        TexBackend *next_color = current_color;
        int next_backbuffer = current_backbuffer;
        if (!execute_pass(cb, &g_reshade.passes[i], current_color, current_backbuffer,
                          &next_color, &next_backbuffer)) {
            LOG("[shader][reshade] pass %zu failed while binding or recording; using original game image\n", i);
            return input;
        }
        current_color = next_color;
        current_backbuffer = next_backbuffer;
    }
    g_reshade_output_active = current_color != input;
    current_color->presented = true;
    return current_color;
}
