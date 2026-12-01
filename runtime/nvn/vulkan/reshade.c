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
#define RESHADE_MAX_SPIRV_BYTES (16u << 20)
#define RESHADE_MAX_UNIFORM_BYTES (1u << 20)
#define RESHADE_MAX_EFFECT_BYTES (8u << 20)

typedef struct {
    uint32_t binding;
    uint32_t sampler_index;
    VkSampler sampler;
    bool srgb;
} ReshadeSampler;

typedef struct {
    uint64_t key;
    bool key_valid;
    bool ready;
    VkShaderModule vertex;
    VkShaderModule fragment;
    VkDescriptorSetLayout set_layouts[3];
    VkPipelineLayout layout;
    VkPipeline pipeline;
    ReshadeSampler samplers[RESHADE_MAX_SAMPLERS];
    size_t sampler_count;
    uint8_t *uniform_data;
    size_t uniform_size;
    uint32_t vertex_count;
    VkPrimitiveTopology topology;
    char effect_path[1024];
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

static void reshade_release(bool wait_for_gpu) {
    bool have_gpu_objects = g_reshade.pipeline || g_reshade.layout ||
                            g_reshade.vertex || g_reshade.fragment ||
                            g_reshade.set_layouts[0] || g_reshade.set_layouts[1] ||
                            g_reshade.set_layouts[2];
    if (wait_for_gpu && have_gpu_objects && g_vk.dev)
        (void)vkDeviceWaitIdle(g_vk.dev);

    if (g_reshade.pipeline) vkDestroyPipeline(g_vk.dev, g_reshade.pipeline, NULL);
    if (g_reshade.layout) vkDestroyPipelineLayout(g_vk.dev, g_reshade.layout, NULL);
    for (int i = 0; i < 3; ++i)
        if (g_reshade.set_layouts[i]) vkDestroyDescriptorSetLayout(g_vk.dev, g_reshade.set_layouts[i], NULL);
    if (g_reshade.vertex) vkDestroyShaderModule(g_vk.dev, g_reshade.vertex, NULL);
    if (g_reshade.fragment) vkDestroyShaderModule(g_vk.dev, g_reshade.fragment, NULL);
    for (size_t i = 0; i < g_reshade.sampler_count; ++i)
        if (g_reshade.samplers[i].sampler)
            vkDestroySampler(g_vk.dev, g_reshade.samplers[i].sampler, NULL);
    free(g_reshade.uniform_data);
    memset(&g_reshade, 0, sizeof g_reshade);
}

static bool same_text_ci(const char *a, const char *b) {
    if (!a || !b) return false;
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return false;
        ++a; ++b;
    }
    return *a == *b;
}

static bool backbuffer_semantic(const MhguReshadeFxTextureInfo *texture) {
    if (!texture) return false;
    if (same_text_ci(texture->semantic, "COLOR") ||
        same_text_ci(texture->semantic, "BACKBUFFER"))
        return true;
    return !texture->semantic[0] &&
           (same_text_ci(texture->name, "BackBuffer") ||
            same_text_ci(texture->name, "BackBufferTex"));
}

static bool find_backbuffer_texture(const MhguReshadeFx *effect,
                                    const char *texture_name) {
    size_t count = mhgu_reshade_fx_texture_count(effect);
    if (count > 512) return false;
    for (size_t i = 0; i < count; ++i) {
        MhguReshadeFxTextureInfo texture = {0};
        if (!mhgu_reshade_fx_get_texture(effect, i, &texture)) continue;
        if (!same_text_ci(texture.name, texture_name)) continue;
        return backbuffer_semantic(&texture) && !texture.storage_access &&
               texture.type == 2; /* texture_type::texture_2d */
    }
    return false;
}

static VkSamplerAddressMode address_mode(int32_t mode, bool *ok) {
    switch (mode) {
    case 1: return VK_SAMPLER_ADDRESS_MODE_REPEAT;             /* wrap */
    case 2: return VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;    /* mirror */
    case 3: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;      /* clamp */
    case 4: return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;    /* border */
    default: *ok = false; return VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    }
}

static VkSampler create_reshade_sampler(const MhguReshadeFxSamplerInfo *info) {
    if (!info) return VK_NULL_HANDLE;
    bool ok = true;
    VkSamplerAddressMode u = address_mode(info->address_u, &ok);
    VkSamplerAddressMode v = address_mode(info->address_v, &ok);
    VkSamplerAddressMode w = address_mode(info->address_w, &ok);
    if (!ok) return VK_NULL_HANDLE;
    uint32_t filter = (uint32_t)info->filter;
    VkSamplerCreateInfo ci = {
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = (filter & 0x04u) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST,
        .minFilter = (filter & 0x10u) ? VK_FILTER_LINEAR : VK_FILTER_NEAREST,
        .mipmapMode = (filter & 0x01u) ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST,
        .addressModeU = u, .addressModeV = v, .addressModeW = w,
        .mipLodBias = info->lod_bias,
        .anisotropyEnable = VK_FALSE,
        .compareEnable = VK_FALSE,
        .minLod = isfinite(info->min_lod) && info->min_lod > 0.0f ? info->min_lod : 0.0f,
        .maxLod = isfinite(info->max_lod) && info->max_lod >= 0.0f ? info->max_lod : 1000.0f,
        .borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK,
        .unnormalizedCoordinates = VK_FALSE
    };
    if (ci.maxLod < ci.minLod) ci.maxLod = ci.minLod;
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
        if (item.set == 2) return false; /* storage images/buffers are not in this first executor */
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

static bool pass_is_supported(const MhguReshadeFx *effect, size_t technique_index,
                              size_t pass_index, MhguReshadeFxPassInfo *pass,
                              char *reason, size_t reason_capacity) {
    if (!mhgu_reshade_fx_get_pass(effect, technique_index, pass_index, pass)) {
        snprintf(reason, reason_capacity, "could not read technique pass metadata");
        return false;
    }
    if (!pass->vertex_entry[0] || !pass->pixel_entry[0] || pass->compute_entry[0]) {
        snprintf(reason, reason_capacity, "only vertex + pixel graphics passes are supported");
        return false;
    }
    if (pass->num_vertices != 3 ||
        (pass->topology != 4 && pass->topology != 5)) {
        snprintf(reason, reason_capacity, "only three-vertex fullscreen triangle passes are supported");
        return false;
    }
    if (pass->viewport_width || pass->viewport_height || pass->viewport_dispatch_z > 1) {
        snprintf(reason, reason_capacity, "custom viewport/dispatch dimensions are not supported");
        return false;
    }
    if (pass->flags & (4u | 8u | 16u)) {
        snprintf(reason, reason_capacity, "sRGB output, blending, or stencil state is not supported by this pass path");
        return false;
    }
    for (size_t i = 0; i < MHGU_RESHADEFX_RENDER_TARGETS; ++i) {
        if (pass->render_target_write_mask[i] != 0x0F) {
            snprintf(reason, reason_capacity, "partial render-target channel masks are not supported");
            return false;
        }
    }
    for (size_t i = 0; i < MHGU_RESHADEFX_RENDER_TARGETS; ++i) {
        if (pass->render_targets[i][0]) {
            snprintf(reason, reason_capacity, "offscreen render targets require the multipass executor");
            return false;
        }
    }

    size_t texture_bindings = mhgu_reshade_fx_pass_texture_binding_count(effect, technique_index, pass_index);
    size_t sampler_bindings = mhgu_reshade_fx_pass_sampler_binding_count(effect, technique_index, pass_index);
    if (texture_bindings != sampler_bindings || sampler_bindings > RESHADE_MAX_SAMPLERS) {
        snprintf(reason, reason_capacity, "separate texture/sampler bindings are not supported by the first pass");
        return false;
    }
    if (mhgu_reshade_fx_pass_storage_binding_count(effect, technique_index, pass_index) != 0) {
        snprintf(reason, reason_capacity, "storage image bindings require the compute/storage executor");
        return false;
    }
    return true;
}

static bool build_sampler_bindings(const MhguReshadeFx *effect,
                                   size_t technique_index, size_t pass_index,
                                   char *reason, size_t reason_capacity) {
    size_t sampler_count = mhgu_reshade_fx_pass_sampler_binding_count(effect, technique_index, pass_index);
    size_t texture_count = mhgu_reshade_fx_pass_texture_binding_count(effect, technique_index, pass_index);
    g_reshade.sampler_count = 0;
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
            snprintf(reason, reason_capacity, "separate image/sampler descriptor bindings need a different layout");
            return false;
        }
        MhguReshadeFxSamplerInfo sampler = {0};
        if (!mhgu_reshade_fx_get_sampler(effect, sampler_binding.index, &sampler)) {
            snprintf(reason, reason_capacity, "pass references an invalid sampler index");
            return false;
        }
        if (!find_backbuffer_texture(effect, sampler.texture_name)) {
            snprintf(reason, reason_capacity, "sampler '%s' does not reference a COLOR/BackBuffer texture",
                     sampler.name);
            return false;
        }
        ReshadeSampler *dst = &g_reshade.samplers[g_reshade.sampler_count];
        dst->binding = sampler_binding.binding;
        dst->sampler_index = sampler_binding.index;
        dst->srgb = sampler.srgb != 0;
        dst->sampler = create_reshade_sampler(&sampler);
        if (!dst->sampler) {
            snprintf(reason, reason_capacity, "could not create sampler '%s'", sampler.name);
            return false;
        }
        g_reshade.sampler_count++;
    }
    (void)texture_count;
    return true;
}

static bool create_reshade_set_layout(const VkBindingInfo *bindings, int binding_count, uint32_t set,
                                      VkDescriptorSetLayout *layout) {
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

static bool build_graphics_pipeline(const MhguReshadeFx *effect, const MhguReshadeFxPassInfo *pass,
                                   VkRenderPass render_pass, char *reason, size_t reason_capacity) {
    char diagnostic[4096] = {0};
    uint32_t *vs_words = NULL, *fs_words = NULL;
    size_t vs_count = 0, fs_count = 0;
    if (!compile_entry_point(effect, pass->vertex_entry, &g_reshade.vertex,
                             &vs_words, &vs_count, diagnostic, sizeof diagnostic)) {
        snprintf(reason, reason_capacity, "vertex SPIR-V: %.3000s", diagnostic[0] ? diagnostic : "compile/module creation failed");
        free(vs_words); free(fs_words);
        return false;
    }
    if (!compile_entry_point(effect, pass->pixel_entry, &g_reshade.fragment,
                             &fs_words, &fs_count, diagnostic, sizeof diagnostic)) {
        snprintf(reason, reason_capacity, "pixel SPIR-V: %.3000s", diagnostic[0] ? diagnostic : "compile/module creation failed");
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
        snprintf(reason, reason_capacity, "SPIR-V descriptor reflection found unsupported resource sets/types");
        return false;
    }

    if (g_reshade.uniform_size && !has_binding(bindings, binding_count, 0, 0)) {
        snprintf(reason, reason_capacity, "uniform data exists but SPIR-V has no set 0 binding 0");
        return false;
    }
    if (!g_reshade.uniform_size && has_binding(bindings, binding_count, 0, 0)) {
        snprintf(reason, reason_capacity, "SPIR-V uniform block has no host storage");
        return false;
    }
    /* SPIR-V may retain module-global sampler declarations that this pass does not reference.
       Keep those reflected layout entries, but require every pass-local binding to exist below. */
    for (size_t i = 0; i < g_reshade.sampler_count; ++i) {
        if (!has_binding(bindings, binding_count, 1, g_reshade.samplers[i].binding)) {
            snprintf(reason, reason_capacity, "SPIR-V is missing sampled-image binding %u",
                     g_reshade.samplers[i].binding);
            return false;
        }
        for (size_t j = 0; j < i; ++j)
            if (g_reshade.samplers[j].binding == g_reshade.samplers[i].binding) {
                snprintf(reason, reason_capacity, "duplicate sampled-image binding %u",
                         g_reshade.samplers[i].binding);
                return false;
            }
    }
    if (g_reshade.uniform_size > g_vk.props.limits.maxUniformBufferRange) {
        snprintf(reason, reason_capacity, "uniform block exceeds the Vulkan maxUniformBufferRange");
        return false;
    }

    for (int set = 0; set < 3; ++set) {
        if (!create_reshade_set_layout(bindings, binding_count, (uint32_t)set,
                                       &g_reshade.set_layouts[set])) {
            snprintf(reason, reason_capacity, "vkCreateDescriptorSetLayout failed for set %d", set);
            return false;
        }
    }
    VkPipelineLayoutCreateInfo layout_info = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = 3,
        .pSetLayouts = g_reshade.set_layouts
    };
    if (vkCreatePipelineLayout(g_vk.dev, &layout_info, NULL, &g_reshade.layout) != VK_SUCCESS) {
        snprintf(reason, reason_capacity, "vkCreatePipelineLayout failed");
        return false;
    }

    VkPipelineShaderStageCreateInfo stages[2] = {
        {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT,
         .module = g_reshade.vertex, .pName = pass->vertex_entry},
        {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
         .module = g_reshade.fragment, .pName = pass->pixel_entry}
    };
    VkPipelineVertexInputStateCreateInfo vertex_input = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO
    };
    VkPrimitiveTopology topology = pass->topology == 5
        ? VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineInputAssemblyStateCreateInfo input_assembly = {
        .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        .topology = topology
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
        .layout = g_reshade.layout, .renderPass = render_pass, .subpass = 0
    };
    VkResult result = vkCreateGraphicsPipelines(g_vk.dev, g_vk.pcache, 1, &pipeline_info, NULL, &g_reshade.pipeline);
    if (result != VK_SUCCESS) {
        snprintf(reason, reason_capacity, "vkCreateGraphicsPipelines failed: %d", result);
        return false;
    }
    g_reshade.vertex_count = pass->num_vertices;
    g_reshade.topology = topology;
    return true;
}

void vk_reshade_poll(TexBackend *input, VkRenderPass render_pass) {
    if (!g_vk.dev || !input || !render_pass) return;

    const char *home = getenv("MHGU_HOME");
    char root[1024], active_system[32] = {0}, kind[32] = {0};
    char effect_name[512] = {0}, preset_name[512] = {0}, format[32] = {0};
    int rn = snprintf(root, sizeof root, "%s", home && *home ? home : ".");
    if (rn <= 0 || (size_t)rn >= sizeof root) return;
    if (home && *home) {
        size_t n = strlen(root);
        if (n + sizeof "/shaders" >= sizeof root) return;
        memcpy(root + n, "/shaders", sizeof "/shaders");
    } else {
        snprintf(root, sizeof root, "shaders");
    }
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
    key = reshade_hash_bytes(key, &render_pass, sizeof render_pass);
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

    bool had_runtime = g_reshade.ready || g_reshade.vertex || g_reshade.fragment ||
                       g_reshade.pipeline || g_reshade.layout;
    reshade_release(had_runtime);
    g_reshade.key = key;
    g_reshade.key_valid = true;

    if (!same_text_ci(active_system, "reshade")) return;
    if (hdr_output) {
        LOG("[shader][reshade] HDR10 presentation is not supported by the current FX pass path; keeping stock HDR output\n");
        return;
    }
    if (framegen_output) {
        LOG("[shader][reshade] frame generation is enabled; keeping stock presentation so generated frames use the same image\n");
        return;
    }
    if (same_text_ci(kind, "preset")) {
        LOG("[shader][reshade] selected preset '%s' is parsed by the UI, but preset technique execution is not wired to Vulkan yet; keeping the stock image\n",
            preset_name);
        return;
    }
    if (!valid_name || !source_ok) {
        LOG("[shader][reshade] selected .fx file is missing, invalid, or exceeds %u MB; keeping the stock image\n",
            (unsigned)(RESHADE_MAX_EFFECT_BYTES >> 20));
        return;
    }

    const char *include_paths[1] = {root};
    char diagnostic[4096] = {0};
    MhguReshadeFx *effect = mhgu_reshade_fx_compile_file(source_path, input->width, input->height,
                                                        include_paths, 1, diagnostic, sizeof diagnostic);
    if (!effect) {
        LOG("[shader][reshade] FX compile failed for %s: %s\n", relative,
            diagnostic[0] ? diagnostic : "unknown compiler error");
        return;
    }

    size_t technique_count = mhgu_reshade_fx_technique_count(effect);
    MhguReshadeFxTechniqueInfo technique = {0};
    MhguReshadeFxPassInfo pass = {0};
    char reason[4096] = {0};
    bool ok = technique_count > 0 &&
              mhgu_reshade_fx_get_technique(effect, 0, &technique) &&
              technique.pass_count == 1 &&
              pass_is_supported(effect, 0, 0, &pass, reason, sizeof reason);
    if (!ok && !reason[0]) {
        snprintf(reason, sizeof reason, "%s", technique_count ? "only one pass in the first technique is supported" :
                 "effect contains no techniques");
    }

    if (ok) ok = build_sampler_bindings(effect, 0, 0, reason, sizeof reason);
    if (ok) {
        size_t uniform_size = 0;
        int query = mhgu_reshade_fx_copy_uniform_storage(effect, NULL, 0, &uniform_size);
        if (query != 0 || uniform_size > RESHADE_MAX_UNIFORM_BYTES) {
            snprintf(reason, sizeof reason, "uniform block is invalid or exceeds %u KB",
                     (unsigned)(RESHADE_MAX_UNIFORM_BYTES >> 10));
            ok = false;
        } else if (uniform_size) {
            g_reshade.uniform_data = malloc(uniform_size);
            if (!g_reshade.uniform_data ||
                mhgu_reshade_fx_copy_uniform_storage(effect, g_reshade.uniform_data,
                                                     uniform_size, &uniform_size) != 0) {
                snprintf(reason, sizeof reason, "could not copy initial ReShade uniform values");
                ok = false;
            } else {
                g_reshade.uniform_size = uniform_size;
            }
        }
    }
    if (ok) ok = build_graphics_pipeline(effect, &pass, render_pass, reason, sizeof reason);
    mhgu_reshade_fx_destroy(effect);

    if (!ok) {
        LOG("[shader][reshade] %s: %s; using stock presentation instead\n", relative,
            reason[0] ? reason : "unsupported effect");
        reshade_release(false);
        g_reshade.key = key;
        g_reshade.key_valid = true;
        return;
    }
    snprintf(g_reshade.effect_path, sizeof g_reshade.effect_path, "%s", relative);
    g_reshade.ready = true;
    LOG("[shader][reshade] Vulkan single-pass effect ready: %s / %s (%ux%u)\n",
        relative, technique.name, input->width, input->height);
}

bool vk_reshade_draw(VkCommandBuffer cb, TexBackend *input,
                     float vx, float vy, float vw, float vh, int turn) {
    if (!g_reshade.ready || !g_reshade.pipeline || !input || !input->image ||
        input->aspect != VK_IMAGE_ASPECT_COLOR_BIT ||
        !cb || !g_vk.sc_extent.width || !g_vk.sc_extent.height || turn != 0 ||
        vk_framegen_enabled())
        return false;

    VkDescriptorSet sets[3] = {
        vk_alloc_set(g_reshade.set_layouts[0]),
        vk_alloc_set(g_reshade.set_layouts[1]),
        vk_alloc_set(g_reshade.set_layouts[2])
    };
    VkWriteDescriptorSet writes[RESHADE_MAX_SAMPLERS + 1];
    VkDescriptorImageInfo image_infos[RESHADE_MAX_SAMPLERS];
    uint32_t write_count = 0;
    VkDescriptorBufferInfo uniform_info = {0};

    if (g_reshade.uniform_size) {
        uint64_t alignment = g_vk.props.limits.minUniformBufferOffsetAlignment;
        if (alignment < 16) alignment = 16;
        VkSpan uniform_span = vk_transient_copy(g_reshade.uniform_data, g_reshade.uniform_size, alignment);
        uniform_info = (VkDescriptorBufferInfo){
            .buffer = uniform_span.buf, .offset = uniform_span.off, .range = g_reshade.uniform_size
        };
        writes[write_count++] = (VkWriteDescriptorSet){
            .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = sets[0], .dstBinding = 0,
            .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
            .pBufferInfo = &uniform_info
        };
    }

    static const VkComponentMapping identity = {0};
    for (size_t i = 0; i < g_reshade.sampler_count; ++i) {
        ReshadeSampler *sampler = &g_reshade.samplers[i];
        VkFormat format = input->format;
        if (!sampler->srgb) {
            if (format == VK_FORMAT_R8G8B8A8_SRGB) format = VK_FORMAT_R8G8B8A8_UNORM;
            else if (format == VK_FORMAT_B8G8R8A8_SRGB) format = VK_FORMAT_B8G8R8A8_UNORM;
        }
        VkImageView view = vk_image_view(input, VK_IMAGE_VIEW_TYPE_2D, format, 0, 1, 0, 1,
                                         identity, VK_IMAGE_ASPECT_COLOR_BIT);
        if (!view) return false;
        image_infos[i] = (VkDescriptorImageInfo){
            .sampler = sampler->sampler, .imageView = view, .imageLayout = VK_IMAGE_LAYOUT_GENERAL
        };
        writes[write_count++] = (VkWriteDescriptorSet){
            .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = sets[1],
            .dstBinding = sampler->binding, .descriptorCount = 1,
            .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &image_infos[i]
        };
    }
    if (write_count) vkUpdateDescriptorSets(g_vk.dev, write_count, writes, 0, NULL);

    VkViewport viewport = {vx, vy, vw, vh, 0.0f, 1.0f};
    float width = (float)g_vk.sc_extent.width;
    float height = (float)g_vk.sc_extent.height;
    if (turn == 1) viewport = (VkViewport){height - vy - vh, vx, vh, vw, 0.0f, 1.0f};
    else if (turn == 3) viewport = (VkViewport){vy, width - vx - vw, vh, vw, 0.0f, 1.0f};
    VkRect2D scissor = {{0, 0}, g_vk.sc_extent};

    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, g_reshade.pipeline);
    vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, g_reshade.layout, 0, 3, sets, 0, NULL);
    vkCmdSetViewport(cb, 0, 1, &viewport);
    vkCmdSetScissor(cb, 0, 1, &scissor);
    vkCmdDraw(cb, g_reshade.vertex_count, 1, 0, 0);
    return true;
}
