#ifndef _LINUX_COMPAT_H_
#define _LINUX_COMPAT_H_

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* ─── 消除 Arduino / ESP32 专有标记 ─── */
#define IRAM_ATTR               /* ESP32 IRAM 放置标记，Linux 无需 */
#define DRAM_ATTR
#define PROGMEM

/* pgm_read_* 在 Linux 上直接解引用（Flash 和 RAM 统一寻址） */
#define pgm_read_word(addr)     (*(const uint16_t *)(addr))
#define pgm_read_byte(addr)     (*(const uint8_t  *)(addr))
#define pgm_read_dword(addr)    (*(const uint32_t *)(addr))

/* Arduino min/max — C++ 已有 std::min/std::max，只在纯C文件中定义 */
#ifndef __cplusplus
#  ifndef min
#    define min(a, b)  (((a) < (b)) ? (a) : (b))
#  endif
#  ifndef max
#    define max(a, b)  (((a) > (b)) ? (a) : (b))
#  endif
#endif

/* Arduino millis() / micros() */
#include <time.h>
static inline unsigned long millis(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned long)(ts.tv_sec * 1000UL + ts.tv_nsec / 1000000UL);
}
static inline unsigned long micros(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned long)(ts.tv_sec * 1000000UL + ts.tv_nsec / 1000UL);
}

/* Arduino delay() */
#include <unistd.h>
static inline void delay(unsigned long ms) { usleep(ms * 1000); }

/* esp_heap_caps / esp_log 由同目录的 stub 头文件提供，无需在此重复定义 */

#endif /* _LINUX_COMPAT_H_ */
