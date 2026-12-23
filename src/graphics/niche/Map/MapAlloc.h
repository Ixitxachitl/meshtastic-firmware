#pragma once

#include "configuration.h" // ARCH_ESP32

#include <stddef.h>
#ifdef ARCH_ESP32
#include <esp_heap_caps.h>
#else
#include <stdlib.h>
#endif

namespace NicheGraphics::MapTiles
{

/// A map-sized buffer: PSRAM only on ESP32, ordinary memory elsewhere. nullptr if there is no room; release with free().
inline void *mapAlloc(size_t bytes)
{
#ifdef ARCH_ESP32
    return heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
    return malloc(bytes);
#endif
}

} // namespace NicheGraphics::MapTiles
