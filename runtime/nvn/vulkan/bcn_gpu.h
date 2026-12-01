// Vulkan compute fallback for BC1-BC5 textures on GPUs without native BC sampling.
#pragma once
#include "vk.h"

// Decode one BC level on the GPU. Returns false when the compute path is unavailable or
// unsuitable; fallback_reason receives a stable explanation for the DetailedLog. On success,
// output is a transfer-source buffer with row_length texels per row.
bool vk_bcn_gpu_decode(VkCommandBuffer cb, int kind, const uint8_t *src, uint32_t width, uint32_t height,
                       uint32_t blocks_wide, uint32_t block_rows, uint32_t texel_bytes, bool linear, uint32_t stride,
                       uint32_t block_height_log2, uint32_t block_depth_log2, VkSpan *output, uint32_t *row_length,
                       const char **fallback_reason);
// Poll completed BC timestamp queries without waiting for the GPU.
void vk_bcn_gpu_poll(void);
