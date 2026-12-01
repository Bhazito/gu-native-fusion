#pragma once

#include "vk.h"

/* ReShade FX's first safe Vulkan slice: one graphics pass sampling only COLOR/BackBuffer. */
void vk_reshade_poll(TexBackend *input, VkRenderPass render_pass);
bool vk_reshade_draw(VkCommandBuffer cb, TexBackend *input,
                     float vx, float vy, float vw, float vh, int turn);
