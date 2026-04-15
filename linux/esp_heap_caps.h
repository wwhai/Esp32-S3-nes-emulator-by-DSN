/* esp_heap_caps.h — Linux stub，替换 ESP32 PSRAM 分配 API */
#pragma once
#include <stdlib.h>
#include <stdint.h>

#define MALLOC_CAP_SPIRAM   0
#define MALLOC_CAP_INTERNAL 0
#define MALLOC_CAP_8BIT     0
#define MALLOC_CAP_DMA      0

static inline void *heap_caps_malloc(size_t size, uint32_t caps) {
    (void)caps; return malloc(size);
}
static inline void *heap_caps_calloc(size_t n, size_t size, uint32_t caps) {
    (void)caps; return calloc(n, size);
}
static inline void *heap_caps_realloc(void *ptr, size_t size, uint32_t caps) {
    (void)caps; return realloc(ptr, size);
}
static inline size_t heap_caps_get_free_size(uint32_t caps) {
    (void)caps; return 0;
}
static inline size_t esp_get_free_heap_size(void) { return 0; }
