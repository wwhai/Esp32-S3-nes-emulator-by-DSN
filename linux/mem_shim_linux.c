/* mem_shim_linux.c — Linux 版内存分配适配（替换 mem_shim.c） */
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include "memguard.h"

void *mem_alloc(int size, bool prefer_fast_memory) {
    (void)prefer_fast_memory;
    void *ptr = malloc(size);
    if (ptr) memset(ptr, 0, size);
    return ptr;
}

void *nes_mem_calloc(size_t nmemb, size_t size) {
    return calloc(nmemb, size);
}

void *nes_mem_malloc(size_t size) {
    return malloc(size);
}

void nes_mem_free(void *ptr) {
    free(ptr);
}
