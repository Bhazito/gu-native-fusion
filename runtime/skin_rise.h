// The default skin of the touch controls (the owner's Rise v2 pictures, runtime/skin_rise.c): PNGs kept in the program,
// named "@pill", "@dodge"... in Layout.image. skin_rise_find gives one's bytes (NULL: not a bundled picture).
#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
const uint8_t *skin_rise_find(const char *name, size_t *size);
#ifdef __cplusplus
}
#endif
