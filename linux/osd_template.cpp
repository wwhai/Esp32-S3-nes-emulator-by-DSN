/*
 * osd_template.cpp — 移植新平台的最小框架
 *
 * 复制此文件，将每个 TODO 替换为目标平台的实现。
 * 不需要修改 src/ 里的任何文件。
 *
 * 必须实现的函数分 4 组：
 *   A. 生命周期   osd_init / osd_shutdown / osd_main
 *   B. 视频       vid_getbuffer / vid_init / vid_shutdown /
 *                 vid_setmode / vid_setpalette / vid_flush
 *   C. 音频       osd_getsoundinfo / osd_setsound
 *   D. 输入       osd_getinput
 *   E. 定时器     osd_installtimer
 *   F. 胶水函数   其余几个固定写法，无需平台相关代码
 */

/* ── 根据目标平台替换这些头文件 ── */
// #include <SDL2/SDL.h>          // Linux/macOS/Windows SDL2
// #include "display_driver.h"    // 嵌入式屏幕驱动
// #include "audio_driver.h"      // 嵌入式音频驱动

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdarg>

extern "C" {
#include "../src/noftypes.h"
#include "../src/bitmap.h"
#include "../src/osd.h"
#include "../src/nofrendo.h"
#include "../src/nesinput.h"
#include "../src/event.h"
#include "../src/nofconfig.h"
}

/* ════════════════════════════════════════════════════
 * 内部状态（按需增减）
 * ════════════════════════════════════════════════════ */
#define NES_W  256
#define NES_H  240

static bitmap_t  *game_bitmap  = nullptr;   /* PPU 写帧缓冲 */
static bool       video_ready  = false;
static uint32_t   g_palette[256];           /* 调色板缓存，格式由平台决定 */

static nesinput_t g_joypad;                 /* 手柄状态 */
static void     (*g_audio_cb)(void *, int) = nullptr; /* APU 音频回调 */
static void     (*g_timer_func)(void)      = nullptr; /* 60Hz 定时回调 */

static const char *g_rom_path = nullptr;

/* ════════════════════════════════════════════════════
 * A. 生命周期
 * ════════════════════════════════════════════════════ */

/* 平台初始化：创建窗口/显示/音频设备 */
extern "C" int osd_init(void) {
    /* TODO: 初始化显示 */
    /* TODO: 初始化音频设备 */

    /* 注册手柄（固定写法） */
    g_joypad.type = INP_JOYPAD0;
    g_joypad.data = 0;
    input_register(&g_joypad);

    return 0;   /* 0=成功，-1=失败 */
}

/* 平台销毁：释放显示/音频资源，停止定时器 */
extern "C" void osd_shutdown(void) {
    /* TODO: 停止定时器 */
    /* TODO: 销毁音频设备 */
    /* TODO: 销毁显示 */
}

/* 主入口：解析参数，调用 main_loop */
extern "C" int osd_main(int argc, char *argv[]) {
    /* TODO: 从 argv 或固定路径取 ROM 文件名 */
    const char *rom = "game.nes";   /* 替换为实际路径 */
    g_rom_path = rom;

    return main_loop(rom, system_nes);  /* 进入核心主循环 */
}

/* ════════════════════════════════════════════════════
 * B. 视频（最重要的部分）
 * ════════════════════════════════════════════════════ */

/* PPU 每帧开始前调用：返回它可以写入的帧缓冲 */
extern "C" bitmap_t *vid_getbuffer(void) {
    if (!game_bitmap)
        game_bitmap = bmp_create(NES_W, NES_H, 0);
    return game_bitmap;
}

/* 初始化帧缓冲 */
extern "C" int vid_init(int width, int height, viddriver_t *drv) {
    (void)drv;
    if (!game_bitmap)
        game_bitmap = bmp_create(NES_W, NES_H, 0);
    video_ready = (game_bitmap != nullptr);
    return video_ready ? 0 : -1;
}

extern "C" void vid_shutdown(void) { video_ready = false; }
extern "C" int  vid_setmode(int w, int h) { (void)w; (void)h; return 0; }

/* PPU 调色板更新（每帧约调用一次） */
extern "C" void vid_setpalette(rgb_t *pal) {
    if (!pal) return;
    for (int i = 0; i < 256; i++) {
        /* TODO: 把 pal[i].r/g/b 转成目标平台的像素格式 */
        /* 示例：RGB565 */
        uint16_t r = pal[i].r >> 3;
        uint16_t g = pal[i].g >> 2;
        uint16_t b = pal[i].b >> 3;
        g_palette[i] = (r << 11) | (g << 5) | b;
    }
}

/*
 * 每帧结束调用：把 game_bitmap 推到屏幕
 *
 * game_bitmap->line[y] 是第 y 行，每像素 1 字节（调色板索引）
 * 用 g_palette[index] 查出目标格式的像素值，然后发给显示硬件
 */
extern "C" void vid_flush(void) {
    if (!video_ready || !game_bitmap) return;

    for (int y = 0; y < NES_H; y++) {
        const uint8_t *src = game_bitmap->line[y];
        for (int x = 0; x < NES_W; x++) {
            uint32_t color = g_palette[src[x]];
            /* TODO: 把 color 写到目标平台的显示缓冲或直接发 SPI */
            (void)color;
        }
    }
    /* TODO: 触发一次屏幕刷新（如 tft.pushImage / SDL_RenderPresent） */
}

extern "C" void osd_getvideoinfo(vidinfo_t *info) {
    info->default_width  = NES_W;
    info->default_height = NES_H;
    info->driver         = nullptr;
}

/* ════════════════════════════════════════════════════
 * C. 音频
 * ════════════════════════════════════════════════════ */

/* 告诉 APU 用什么采样率 */
extern "C" void osd_getsoundinfo(sndinfo_t *info) {
    info->sample_rate = 44100;  /* TODO: 改成平台支持的采样率 */
    info->bps         = 16;
}

/* APU 注册它的产声回调（固定写法，存起来供音频中断使用） */
extern "C" void osd_setsound(void (*playfunc)(void *buf, int len)) {
    g_audio_cb = playfunc;
}

/*
 * 音频中断/DMA回调里调用方式（伪代码）：
 *
 *   if (g_audio_cb)
 *       g_audio_cb(audio_buffer, num_samples);
 */

extern "C" void osd_stopsound(void) {
    /* TODO: 暂停音频输出 */
}

extern "C" void osd_writesound(void *buf, int len) { (void)buf; (void)len; }

/* ════════════════════════════════════════════════════
 * D. 输入
 * ════════════════════════════════════════════════════ */

/*
 * 每帧调用：读取当前按键状态，填入 g_joypad.data
 *
 * 按位或对应的 INP_PAD_* 宏：
 *   INP_PAD_A / INP_PAD_B / INP_PAD_SELECT / INP_PAD_START
 *   INP_PAD_UP / INP_PAD_DOWN / INP_PAD_LEFT / INP_PAD_RIGHT
 */
extern "C" void osd_getinput(void) {
    int data = 0;

    /* TODO: 读取平台按键，例如 GPIO、HID、SDL 键盘等 */
    // if (button_A_pressed())     data |= INP_PAD_A;
    // if (button_B_pressed())     data |= INP_PAD_B;
    // if (button_UP_pressed())    data |= INP_PAD_UP;
    // if (button_DOWN_pressed())  data |= INP_PAD_DOWN;
    // if (button_LEFT_pressed())  data |= INP_PAD_LEFT;
    // if (button_RIGHT_pressed()) data |= INP_PAD_RIGHT;
    // if (button_START_pressed()) data |= INP_PAD_START;
    // if (button_SELECT_pressed())data |= INP_PAD_SELECT;

    g_joypad.data = data;
}

extern "C" void osd_getmouse(int *x, int *y, int *btn) { *x=0; *y=0; *btn=0; }

/* ════════════════════════════════════════════════════
 * E. 定时器（60Hz 心跳）
 * ════════════════════════════════════════════════════ */

/*
 * 引擎调用此函数注册一个 freq Hz 的定时器，每次触发时调用 func()
 * func() 内部执行 nofrendo_ticks++ 以驱动帧节奏
 *
 * 实现方式因平台不同：
 *   Linux:     setitimer(ITIMER_REAL) + SIGALRM
 *   ESP32:     esp_timer_create / esp_timer_start_periodic
 *   RTOS:      xTimerCreate
 *   裸机:      硬件定时器中断
 */
extern "C" int osd_installtimer(int freq, void *func, int funcsize,
                                void *counter, int countersize) {
    (void)funcsize; (void)counter; (void)countersize;
    g_timer_func = (void (*)(void))func;

    /* TODO: 设置平台定时器，周期 = 1000000 / freq 微秒 */
    /* 在定时器回调里调用：if (g_timer_func) g_timer_func(); */

    return 0;
}

/* ════════════════════════════════════════════════════
 * F. 胶水函数（固定写法，无需修改）
 * ════════════════════════════════════════════════════ */
extern "C" int  nofrendo_log_init(void)    { return 0; }
extern "C" void nofrendo_log_shutdown(void) {}
extern "C" int  nofrendo_log_print(const char *s) { if (s) fputs(s, stdout); return 0; }
extern "C" int  nofrendo_log_printf(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    int n = vprintf(fmt, ap); va_end(ap); return n;
}
extern "C" void nofrendo_log_assert(int expr, int line, const char *file, char *msg) {
    if (!expr) fprintf(stderr, "ASSERT: %s:%d %s\n", file, line, msg ? msg : "");
}

extern "C" int  osd_gettime(void)               { return 0; /* TODO: 返回毫秒时间戳 */ }
extern "C" int  osd_makesnapname(char *, int)    { return 0; }
extern "C" void osd_togglefullscreen(int)        {}
extern "C" void osd_initvideo(int *lines)        { *lines = NES_H; }
extern "C" void osd_shutdownvideo(void)          {}
extern "C" void osd_setscreen(int,int,int,int)   {}
extern "C" int  show_menu(void)                  { return 0; }
extern "C" const char *get_selected_game(void)   { return g_rom_path ? g_rom_path : "game.nes"; }

extern "C" char *osd_newextension(char *str, char *ext) {
    char *dot = strrchr(str, '.'); if (dot) strcpy(dot, ext); return str;
}
extern "C" void osd_fullname(char *full, const char *shortname) {
    strcpy(full, shortname);
}

/* ROM 文件读取（流式，无需预加载） */
static FILE *g_rom_file = nullptr;
extern "C" int   osd_rom_open(const char *path)       { g_rom_file = fopen(path, "rb"); return g_rom_file ? 0 : -1; }
extern "C" int   osd_rom_read(void *dst, int len)     { return g_rom_file ? (int)fread(dst,1,len,g_rom_file) : -1; }
extern "C" void  osd_rom_close(void)                  { if (g_rom_file) { fclose(g_rom_file); g_rom_file=nullptr; } }
extern "C" char *osd_getromdata(void)                 { return nullptr; }
extern "C" void  osd_release_romdata(void)             {}

/* ════════════════════════════════════════════════════
 * main()
 * ════════════════════════════════════════════════════ */
int main(int argc, char *argv[]) {
    return nofrendo_main(argc, argv);
}
