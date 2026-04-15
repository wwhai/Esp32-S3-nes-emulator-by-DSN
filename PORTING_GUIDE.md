# Nofrendo NES 模拟器移植教程

> 本教程以"将 Nofrendo 移植到一个全新平台"为目标，
> 从原理出发，逐步讲解每一步操作和背后的设计逻辑。

---

## 一、架构原理：为什么移植这么简单

### 1.1 两层分离设计

Nofrendo 的整个代码库分为两个完全独立的层：

```
┌─────────────────────────────────────────────────────────────┐
│                    模拟器核心  src/                          │
│                                                             │
│  nes6502.c   ─ 6502 CPU 模拟                                │
│  nes_ppu.c   ─ 图形处理单元（渲染图块、精灵、背景）         │
│  nes_apu.c   ─ 音频处理单元（方波、三角波、噪声合成）       │
│  nes_mmc.c   ─ 存储器映射控制（mapper 切换）                │
│  nes_rom.c   ─ ROM 文件解析（iNES 格式）                    │
│  nofrendo.c  ─ 主循环胶水代码                               │
│                                                             │
│  这些文件 ★永远不动★，不含任何硬件相关代码                  │
├─────────────────────────────────────────────────────────────┤
│              OSD 平台层  (由移植者实现)                      │
│                                                             │
│  接口定义：src/osd.h + src/vid_drv.h                        │
│                                                             │
│  ESP32 实现：src/osd.cpp      → 操 TFT/I2S/GPIO            │
│  Linux 实现：linux/osd_linux.cpp → 操 SDL2                  │
│  你的平台：  your/osd_your.cpp  → 操你的硬件                │
└─────────────────────────────────────────────────────────────┘
```

**核心的代码只依赖接口（`osd.h`），从不直接调用任何平台 API。**
移植 = 实现 `osd.h` 中声明的那些函数。

---

### 1.2 调用链全景

```
main()                              ← 你写的入口（osd_your.cpp）
 └─ nofrendo_main()                 ← nofrendo.c（核心 C 文件）
     ├─ nofrendo_log_init()         ← 你实现
     ├─ event_init()                ← 核心内部
     └─ osd_main(argc, argv)        ← 反调回你的代码
          └─ main_loop(rom, type)   ← nofrendo.c（核心主循环）
               ├─ osd_init()        ← 你实现：初始化平台
               ├─ vid_init()        ← 你实现：初始化帧缓冲
               ├─ osd_installtimer()← 你实现：设置 60Hz 定时器
               └─ while(!quit)      ← 主循环
                    ├─ [CPU执行]
                    ├─ [PPU渲染]
                    │    └─ vid_setpalette()  ← 你实现
                    ├─ vid_flush()            ← 你实现：推帧到屏幕
                    ├─ osd_getinput()         ← 你实现：读按键
                    └─ [APU输出]
                         └─ osd_setsound()   ← 你实现（注册回调）
```

注意其中的**反向调用**：`nofrendo_main` → `osd_main` → `main_loop`。
这是刻意设计的，让平台层有机会在进入主循环前解析命令行、弹出文件选择菜单等。

---

### 1.3 数据流：一帧的生命周期

```
① PPU 渲染阶段（nes_ppu.c 内部）
   ┌───────────────────────────────────────────────┐
   │ CHR-ROM 图块数据（8×8 像素，2-bit 颜色索引）   │
   │    +                                          │
   │ Nametable（背景布局表）                        │
   │    +                                          │
   │ OAM 精灵坐标表                                 │
   │    ↓                                          │
   │ game_bitmap->line[y][x] = 调色板索引 (0~63)   │ ← 8-bit/像素
   └───────────────────────────────────────────────┘

② vid_setpalette()（更新调色板）
   调色板索引 → RGB888(pal[i].r/g/b) → 你的目标格式(g_palette[i])

③ vid_flush()（你的核心任务）
   for y in 0..239:
     for x in 0..255:
       pixel = g_palette[ game_bitmap->line[y][x] ]
       写入屏幕缓冲或直接发 SPI
   触发一次刷新
```

`game_bitmap` 是 PPU 和平台层之间的**唯一共享数据**，
PPU 写索引，`vid_flush` 把索引查成颜色推给屏幕。

---

## 二、移植前的准备工作

### 2.1 了解目标平台需要哪些能力

移植前先确认你的平台能提供：

| 能力         | 最低要求                             | 说明                                    |
| ------------ | ------------------------------------ | --------------------------------------- |
| **显示**     | 256×240 像素，能写颜色               | 任何接口皆可：SPI/并口/HDMI/framebuffer |
| **音频**     | PCM 输出，≥16kHz，16-bit             | 可无声音（空实现跳过）                  |
| **输入**     | 8 个按键（上下左右+AB+Start+Select） | GPIO/HID/键盘均可                       |
| **定时器**   | 能产生 60Hz 精确中断                 | 硬件定时器/OS定时器                     |
| **文件系统** | 能读取 .nes 文件                     | SD卡/Flash/内存                         |
| **内存**     | ≥512KB RAM                           | NES 用约 300KB，缓冲区另算              |

### 2.2 文件结构规划

```
your_platform/
├── osd_your.cpp        ← 移植的核心文件（本教程的主角）
├── mem_shim_your.c     ← 内存分配适配（如平台有特殊内存）
├── platform_compat.h   ← 消除平台专有宏（如果需要）
└── Makefile / CMake    ← 构建系统
```

---

## 三、逐步实现各函数组

### Step 1：内存适配 `mem_shim_your.c`

**原理**：核心代码用 `mem_alloc()`/`nes_mem_calloc()` 分配内存，
这两个函数在 `src/mem_shim.c` 里实现（ESP32 版用 PSRAM）。
移植时提供自己的版本，Makefile 里排除原文件。

```c
/* mem_shim_your.c */
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include "memguard.h"

void *mem_alloc(int size, bool prefer_fast_memory) {
    (void)prefer_fast_memory;
    /* 如果有特殊快速内存（如 SRAM），在这里优先分配 */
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
```

---

### Step 2：消除编译障碍 `platform_compat.h`

**原理**：`src/` 里的代码有一些 Arduino/ESP32 专用标记，在其他平台编译会报错。
用一个头文件把它们变成空操作或等价替代。

通过 Makefile 的 `-include` 选项全局注入，所有 .c/.cpp 文件都会自动包含它：

```makefile
CFLAGS = ... -include $(LINDIR)/platform_compat.h
```

```c
/* platform_compat.h */
#ifndef _PLATFORM_COMPAT_H_
#define _PLATFORM_COMPAT_H_

/* ── ESP32/Arduino 专有标记 → 空操作 ── */
#define IRAM_ATTR           /* ESP32: 强制放入 IRAM，其他平台忽略 */
#define DRAM_ATTR
#define PROGMEM

/* ── AVR/Arduino Flash 读取宏 → 直接内存读取 ── */
#define pgm_read_word(addr)  (*(const uint16_t *)(addr))
#define pgm_read_byte(addr)  (*(const uint8_t  *)(addr))
#define pgm_read_dword(addr) (*(const uint32_t *)(addr))

/* ── Arduino min/max（只在 C 文件中定义，避免与 C++ std:: 冲突） ── */
#ifndef __cplusplus
#  ifndef min
#    define min(a, b)  (((a) < (b)) ? (a) : (b))
#  endif
#  ifndef max
#    define max(a, b)  (((a) > (b)) ? (a) : (b))
#  endif
#endif

/* ── 时间函数 ── */
/* 替换成目标平台的毫秒/微秒计时 */
#include <time.h>
static inline unsigned long millis(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned long)(ts.tv_sec * 1000UL + ts.tv_nsec / 1000000UL);
}

#endif
```

> **注意**：`min`/`max` 必须用 `#ifndef __cplusplus` 保护。
> C++ 标准库已有 `std::min`/`std::max` 模板，直接定义宏会导致编译器
> 报 `'constexpr' static data member must have an initializer` 错误。

---

### Step 3：实现生命周期函数

**原理**：`osd_init` 是平台初始化的唯一入口，在进入主循环之前被调用一次。

```cpp
extern "C" int osd_init(void) {
    /* 1. 初始化显示设备 */
    display_init();    // 你的屏幕初始化

    /* 2. 初始化音频设备（失败可继续，只是没声音） */
    if (audio_init(44100) != 0)
        fprintf(stderr, "Audio init failed, continuing silently\n");

    /* 3. 注册手柄（固定写法，必须调用） */
    g_joypad.type = INP_JOYPAD0;
    g_joypad.data = 0;
    input_register(&g_joypad);          // 告诉核心"我有一个手柄"

    return 0;   // 0=成功 / -1=失败（会终止启动）
}

extern "C" void osd_shutdown(void) {
    /* 销毁顺序建议：定时器 → 音频 → 显示 */
    timer_stop();
    audio_destroy();
    display_destroy();
}

extern "C" int osd_main(int argc, char *argv[]) {
    /* 在这里解析 ROM 路径 */
    const char *rom = argc > 1 ? argv[1] : "game.nes";
    g_rom_path = rom;

    /* 调用核心主循环，传入 ROM 路径 */
    return main_loop(rom, system_nes);
}
```

---

### Step 4：实现视频管线（最关键）

**原理详解**：

```
game_bitmap 内存布局：
  game_bitmap->line[0] → uint8_t[256]  第 0 行，256 个调色板索引
  game_bitmap->line[1] → uint8_t[256]  第 1 行
  ...
  game_bitmap->line[239]→ uint8_t[256] 第 239 行

每个像素值范围：0~63（NES 调色板共 64 色）
但数组是 256 宽，高位可能有精灵透明色等特殊值
建议用 & 0x3F 做掩码，或直接让 g_palette[256] 涵盖所有情况
```

**`vid_setpalette`** — 调色板转换（约每帧 1 次）：

```cpp
extern "C" void vid_setpalette(rgb_t *pal) {
    if (!pal) return;
    for (int i = 0; i < 256; i++) {
        /*
         * pal[i].r/g/b 是 0~255 的标准 RGB888
         * 转换成目标平台的像素格式：
         */

        /* 示例 A：RGB565（SPI 屏幕常用） */
        uint16_t r = pal[i].r >> 3;   // 5 bit
        uint16_t g = pal[i].g >> 2;   // 6 bit
        uint16_t b = pal[i].b >> 3;   // 5 bit
        g_palette[i] = (r << 11) | (g << 5) | b;

        /* 示例 B：ARGB8888（SDL2/framebuffer 常用） */
        // g_palette[i] = 0xFF000000
        //              | (pal[i].r << 16)
        //              | (pal[i].g <<  8)
        //              | (pal[i].b);
    }
}
```

**`vid_flush`** — 推帧到屏幕（每帧 1 次，是性能瓶颈）：

```cpp
extern "C" void vid_flush(void) {
    if (!video_ready || !game_bitmap) return;

    /*
     * 方案 A：一次性建立像素缓冲，再批量发送（适合 DMA/SPI）
     */
    static uint16_t framebuf[256 * 240];
    for (int y = 0; y < 240; y++) {
        const uint8_t *src = game_bitmap->line[y];
        uint16_t      *dst = framebuf + y * 256;
        for (int x = 0; x < 256; x++)
            dst[x] = (uint16_t)g_palette[src[x]];
    }
    // 一次 DMA 传输
    spi_dma_send(framebuf, sizeof(framebuf));

    /*
     * 方案 B：逐行发送（适合内存极小的平台）
     */
    // for (int y = 0; y < 240; y++) {
    //     uint16_t linebuf[256];
    //     for (int x = 0; x < 256; x++)
    //         linebuf[x] = g_palette[game_bitmap->line[y][x]];
    //     display_write_line(y, linebuf, 256);
    // }
}
```

> **性能提示**：`vid_flush` 在 60Hz 下每秒调用 60 次，每次处理 256×240=61440 像素。
> 如果平台有 DMA，一定要用 DMA 批量传输，不要用软件逐像素 SPI。

---

### Step 5：实现音频

**原理**：APU（nes_apu.c）不主动输出音频，而是提供一个 `process(buf, samples)` 函数。
你需要在音频中断/DMA 回调里**主动调用**这个函数，让它填充缓冲区。

```
注册流程：
① nes.c 调用 osd_setsound(nes.apu->process)
② 你把这个函数指针存入 g_audio_cb
③ 你的音频中断触发时，调用 g_audio_cb(buffer, samples)
④ APU 填充 buffer，DMA 把 buffer 发给 DAC
```

```cpp
static void (*g_audio_cb)(void *buf, int len) = nullptr;

extern "C" void osd_getsoundinfo(sndinfo_t *info) {
    info->sample_rate = 44100;  // 告诉 APU 用什么采样率合成
    info->bps         = 16;     // 16-bit signed PCM
}

extern "C" void osd_setsound(void (*playfunc)(void *buf, int len)) {
    g_audio_cb = playfunc;       // 存起来
}

/* 在你的音频中断/回调里这样调用： */
void your_audio_interrupt(int16_t *buffer, int num_samples) {
    if (g_audio_cb)
        g_audio_cb(buffer, num_samples);  // APU 填充 PCM 数据
    else
        memset(buffer, 0, num_samples * 2);
}
```

> **可选项**：如果平台没有音频，只需让 `osd_getsoundinfo` 和 `osd_setsound`
> 是空函数即可，模拟器会正常运行（只是没声音）。

---

### Step 6：实现输入

**原理**：每帧 `osd_getinput` 被调用一次（在 `vid_flush` 之后立刻调用）。
你把当前所有按键状态压缩成一个 bitmask 填入 `g_joypad.data`。

```cpp
extern "C" void osd_getinput(void) {
    int data = 0;

    /* 根据平台替换具体的读取方式 */

    /* GPIO 方式（ESP32 active-LOW） */
    if (!digitalRead(PIN_A))      data |= INP_PAD_A;
    if (!digitalRead(PIN_B))      data |= INP_PAD_B;
    if (!digitalRead(PIN_UP))     data |= INP_PAD_UP;
    if (!digitalRead(PIN_DOWN))   data |= INP_PAD_DOWN;
    if (!digitalRead(PIN_LEFT))   data |= INP_PAD_LEFT;
    if (!digitalRead(PIN_RIGHT))  data |= INP_PAD_RIGHT;
    if (!digitalRead(PIN_START))  data |= INP_PAD_START;
    if (!digitalRead(PIN_SELECT)) data |= INP_PAD_SELECT;

    /* SDL2 键盘方式 */
    // const uint8_t *keys = SDL_GetKeyboardState(NULL);
    // if (keys[SDL_SCANCODE_Z])     data |= INP_PAD_A;
    // if (keys[SDL_SCANCODE_X])     data |= INP_PAD_B;
    // if (keys[SDL_SCANCODE_UP])    data |= INP_PAD_UP;
    // ...

    g_joypad.data = data;
}
```

---

### Step 7：实现定时器（60Hz 心跳）

**原理**：NES 标准帧率是 60Hz（NTSC）。引擎需要一个精确的 60Hz 信号来驱动帧节奏。
`nofrendo.c` 内部有一个全局变量 `nofrendo_ticks`，
定时器回调每次把它递增 1，主循环检测到 tick 就执行一帧。

```
osd_installtimer(60, timer_isr_func, ...)
                  ↑   ↑
                 60Hz  内部函数，执行 nofrendo_ticks++

你只需要：每 1/60 秒调用一次 func()
```

```cpp
static void (*g_timer_func)(void) = nullptr;

extern "C" int osd_installtimer(int freq, void *func, int funcsize,
                                void *counter, int countersize) {
    (void)funcsize; (void)counter; (void)countersize;
    g_timer_func = (void (*)(void))func;

    /* ── Linux：POSIX 间隔定时器 ── */
    struct sigaction sa = {};
    sa.sa_handler = [](int){ if (g_timer_func) g_timer_func(); };
    sigaction(SIGALRM, &sa, nullptr);
    struct itimerval tv = {};
    tv.it_interval.tv_usec = 1000000 / freq;   // 16666 µs = 60Hz
    tv.it_value = tv.it_interval;
    setitimer(ITIMER_REAL, &tv, nullptr);

    /* ── ESP32：esp_timer ── */
    // esp_timer_handle_t timer;
    // esp_timer_create_args_t args = {
    //     .callback = [](void*){ if (g_timer_func) g_timer_func(); },
    // };
    // esp_timer_create(&args, &timer);
    // esp_timer_start_periodic(timer, 1000000 / freq);  // 微秒

    /* ── RTOS：FreeRTOS 软件定时器 ── */
    // TimerHandle_t t = xTimerCreate("nes", pdMS_TO_TICKS(1000/freq),
    //                                pdTRUE, NULL,
    //                                [](TimerHandle_t){ g_timer_func(); });
    // xTimerStart(t, 0);

    /* ── 裸机：硬件定时器中断 ── */
    // hw_timer_init(freq);   // 配置定时器产生 freq Hz 中断
    // hw_timer_set_isr([]{ g_timer_func(); });

    return 0;
}
```

---

## 四、构建系统配置

**关键原则**：构建系统决定用哪个平台实现，而不是靠 `#ifdef`。

### Makefile 示例

```makefile
TARGET  = nes_emu
SRCDIR  = ../src

# ─── 排除 ESP32 专用文件 ───
EXCLUDE = $(SRCDIR)/osd.cpp \
          $(SRCDIR)/mem_shim.c

# ─── 核心文件（所有 .c，减去排除项）───
CORE_C   = $(filter-out $(EXCLUDE), $(wildcard $(SRCDIR)/*.c))
CORE_CPP = $(filter-out $(EXCLUDE), $(wildcard $(SRCDIR)/*.cpp))

# ─── 平台文件（你写的）───
PLATFORM_C   = mem_shim_your.c
PLATFORM_CPP = osd_your.cpp

ALL_SRC = $(CORE_C) $(CORE_CPP) $(PLATFORM_C) $(PLATFORM_CPP)

CFLAGS = -O2 -I$(SRCDIR) -I. \
         -include platform_compat.h \   # 全局注入兼容头
         -DYOUR_PLATFORM

CXXFLAGS = $(CFLAGS) -std=c++17
```

### CMakeLists.txt 示例（ESP-IDF / CMake 构建）

```cmake
# 排除 src/osd.cpp 和 src/mem_shim.c
file(GLOB CORE_C   ${SRCDIR}/*.c)
file(GLOB CORE_CPP ${SRCDIR}/*.cpp)
list(REMOVE_ITEM CORE_C   ${SRCDIR}/mem_shim.c)
list(REMOVE_ITEM CORE_CPP ${SRCDIR}/osd.cpp)

add_executable(nes_emu
    ${CORE_C}
    ${CORE_CPP}
    mem_shim_your.c
    osd_your.cpp
)
target_compile_options(nes_emu PRIVATE
    -include ${CMAKE_CURRENT_SOURCE_DIR}/platform_compat.h
)
```

---

## 五、C/C++ 混合编译：extern "C" 的作用

因为 `osd_your.cpp` 是 C++ 文件，但它实现的函数要被 C 文件调用，
必须禁用 C++ 的**名称修饰（Name Mangling）**。

```
C++ 编译器默认行为：
  void vid_flush(void)  →  符号名：_Z9vid_flushv   ← C 文件找不到！

加了 extern "C" 之后：
  extern "C" void vid_flush(void) → 符号名：vid_flush  ← C 文件能找到
```

两种写法等价：

```cpp
// 写法 A：每个函数单独标记
extern "C" void vid_flush(void) { ... }
extern "C" int  osd_init(void)  { ... }

// 写法 B：批量标记一段（推荐用于头文件 include）
extern "C" {
#include "osd.h"
#include "nofrendo.h"
}
```

---

## 六、移植检查清单

按顺序完成以下检查，遇到问题可快速定位：

```
□ Step 1: mem_shim_your.c 编译通过，mem_alloc/nes_mem_calloc 符号存在
□ Step 2: platform_compat.h 消除所有 undefined IRAM_ATTR / pgm_read_* 错误
□ Step 3: osd_init() 返回 0，控制台打印 "osd_init OK"
□ Step 4: vid_init() 返回 0，控制台打印 "vid_init OK"
□ Step 5: osd_installtimer() 设置成功，打印定时器 Hz
□ Step 6: 屏幕出现任意画面（哪怕乱码）→ vid_flush 在工作
□ Step 7: 调色板正确 → 颜色正常（不再乱色）
□ Step 8: 按键响应 → osd_getinput 在工作
□ Step 9: 帧率稳定 60fps → 定时器精度正常
□ Step 10: 音频正常 → g_audio_cb 被正确调用
```

---

## 七、常见问题

### Q1：编译时 `undefined reference to 'vid_flush'`
**原因**：`osd_your.cpp` 里没加 `extern "C"`，链接器找到的是修饰后的 C++ 符号。
**解决**：所有实现 OSD 接口的函数都加 `extern "C"`。

### Q2：画面颜色全错
**原因**：`vid_setpalette` 里像素格式转换错误。
**解决**：确认目标平台的像素格式（RGB565/BGR565/ARGB8888），检查位移方向。

### Q3：运行速度明显低于 60fps
**原因**：`vid_flush` 里逐像素 SPI 发送太慢。
**解决**：先把整帧转成像素缓冲，再一次性 DMA 发送。

### Q4：`min`/`max` 相关编译错误
**原因**：`platform_compat.h` 里没用 `#ifndef __cplusplus` 保护 min/max 定义。
**解决**：参考 Step 2 里的写法，只在纯 C 环境定义这两个宏。

### Q5：音频有杂音/爆音
**原因**：APU 采样率与实际音频硬件采样率不匹配，或缓冲区大小不对。
**解决**：`osd_getsoundinfo` 里的 `sample_rate` 必须和音频设备初始化时的采样率一致。

### Q6：定时器不准，帧率忽高忽低
**原因**：使用了软件延时（`delay(16)`）代替真正的硬件定时器。
**解决**：必须用硬件定时器中断或 OS 定时器，不能用 sleep/delay 轮询。

---

## 八、移植工作量参考

| 平台类型                | 预计工作量   | 主要难点                         |
| ----------------------- | ------------ | -------------------------------- |
| Linux / macOS（SDL2）   | 1~2 天       | 几乎无难点，参考 `osd_linux.cpp` |
| Windows（SDL2/DirectX） | 1~3 天       | 路径分隔符、min/max 宏冲突       |
| ESP32（Arduino）        | 已有，直接用 | —                                |
| 其他 MCU + RTOS         | 3~7 天       | 内存分配、定时器精度             |
| 裸机嵌入式              | 1~2 周       | 无 OS，所有驱动都要手写          |

核心 `src/` 65 个文件、约 8000 行代码——**一行都不需要动**。

---

*参考实现：`linux/osd_linux.cpp`（SDL2），`src/osd.cpp`（ESP32 Arduino）*
