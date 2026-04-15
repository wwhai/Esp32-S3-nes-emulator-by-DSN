/*
 * osd_linux.cpp — Linux SDL2 平台适配层
 * 替换原 ESP32 的 osd.cpp，实现相同的 C 接口
 *
 * 键盘映射：
 *   方向键        → D-Pad
 *   Z             → A 键
 *   X             → B 键
 *   Enter         → Start
 *   Right Shift   → Select
 *   Esc           → 退出
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdarg>
#include <csignal>
#include <sys/time.h>

#include <SDL2/SDL.h>

extern "C" {
#include "../src/noftypes.h"
#include "../src/bitmap.h"
#include "../src/osd.h"
#include "../src/nofrendo.h"
#include "../src/nesinput.h"
#include "../src/event.h"
#include "../src/nofconfig.h"
}

/* ─────────────────────────────────────────────────
 * 常量
 * ───────────────────────────────────────────────── */
#define NES_W   256
#define NES_H   240
#define SCALE   3           /* 窗口放大倍数：256×3=768, 240×3=720 */

/* ─────────────────────────────────────────────────
 * SDL2 全局对象
 * ───────────────────────────────────────────────── */
static SDL_Window   *g_window   = nullptr;
static SDL_Renderer *g_renderer = nullptr;
static SDL_Texture  *g_texture  = nullptr;   /* NES_W × NES_H, RGB888 */

/* ─────────────────────────────────────────────────
 * 视频缓冲
 * ───────────────────────────────────────────────── */
static bitmap_t *game_bitmap = nullptr;
static bool      video_ready = false;

/* NES 64色调色板 → RGB888（在 osd_setpalette 时填充） */
static uint32_t  g_palette[256];  /* ARGB8888，SDL_PIXELFORMAT_ARGB8888 */

/* ─────────────────────────────────────────────────
 * 音频
 * ───────────────────────────────────────────────── */
#define AUDIO_SAMPLE_RATE  44100
#define AUDIO_BUF_SAMPLES  1024

static SDL_AudioDeviceID g_audio_dev = 0;
static void (*g_audio_cb)(void *buf, int len) = nullptr;

/* SDL2 音频回调（在音频线程调用）*/
static void sdl_audio_callback(void *userdata, uint8_t *stream, int len) {
    (void)userdata;
    int samples = len / 2;   /* 16-bit mono */
    if (g_audio_cb) {
        /* APU 输出 16-bit signed mono */
        g_audio_cb(stream, samples);
        /* 转成立体声（左右相同）*/
        int16_t *s = (int16_t *)stream;
        /* APU 写的是 mono，SDL 配置 stereo：需要展开 */
        /* 从末尾往前展开，避免覆盖 */
        int mono_samples = samples / 2;
        for (int i = mono_samples - 1; i >= 0; i--) {
            int16_t v = s[i];
            s[i * 2]     = v;
            s[i * 2 + 1] = v;
        }
    } else {
        memset(stream, 0, len);
    }
}

/* ─────────────────────────────────────────────────
 * 定时器（SIGALRM → nofrendo_ticks++）
 * ───────────────────────────────────────────────── */
static void (*g_timer_func)(void) = nullptr;

static void sigalrm_handler(int) {
    if (g_timer_func) g_timer_func();
}

/* ─────────────────────────────────────────────────
 * 手柄
 * ───────────────────────────────────────────────── */
static nesinput_t g_joypad;

/* ─────────────────────────────────────────────────
 * ROM 文件流
 * ───────────────────────────────────────────────── */
static FILE *g_rom_file = nullptr;
char        *global_rom_data = nullptr;
int          global_rom_size = 0;

/* ═══════════════════════════════════════════════════
 * 日志接口
 * ═══════════════════════════════════════════════════ */
extern "C" int nofrendo_log_init(void)    { return 0; }
extern "C" void nofrendo_log_shutdown(void) {}

extern "C" int nofrendo_log_print(const char *s) {
    if (s) fputs(s, stdout);
    return 0;
}

extern "C" int nofrendo_log_printf(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    int n = vprintf(fmt, ap);
    va_end(ap);
    fflush(stdout);
    return n;
}

extern "C" void nofrendo_log_assert(int expr, int line, const char *file, char *msg) {
    if (!expr)
        fprintf(stderr, "ASSERT FAILED: %s:%d %s\n", file ? file : "?", line, msg ? msg : "");
}

/* ═══════════════════════════════════════════════════
 * 视频接口
 * ═══════════════════════════════════════════════════ */

/* PPU 调用：返回它可以写入的帧缓冲 bitmap */
extern "C" bitmap_t *vid_getbuffer(void) {
    if (!game_bitmap)
        game_bitmap = bmp_create(NES_W, NES_H, 0);
    video_ready = (game_bitmap && game_bitmap->data);
    return game_bitmap;
}

extern "C" int vid_init(int width, int height, viddriver_t *drv) {
    (void)drv;
    if (!game_bitmap)
        game_bitmap = bmp_create(NES_W, NES_H, 0);
    video_ready = (game_bitmap && game_bitmap->data);
    return video_ready ? 0 : -1;
}

extern "C" void vid_shutdown(void)  { video_ready = false; }
extern "C" int  vid_setmode(int w, int h) { (void)w; (void)h; return 0; }

extern "C" void vid_setpalette(rgb_t *pal) {
    if (!pal) return;
    for (int i = 0; i < 256; i++) {
        /* SDL_PIXELFORMAT_ARGB8888: 0xAARRGGBB */
        g_palette[i] = (0xFF000000u)
                     | ((uint32_t)pal[i].r << 16)
                     | ((uint32_t)pal[i].g <<  8)
                     | ((uint32_t)pal[i].b);
    }
}

/* 每帧末尾由 nes.c 的 system_video() 调用 */
extern "C" void vid_flush(void) {
    if (!video_ready || !game_bitmap) return;

    /* ---------- 1. 把 8-bit 调色板索引帧转成 ARGB8888 ---------- */
    uint32_t pixels[NES_W * NES_H];
    for (int y = 0; y < NES_H; y++) {
        const uint8_t *src = game_bitmap->line[y];
        uint32_t      *dst = pixels + y * NES_W;
        for (int x = 0; x < NES_W; x++)
            dst[x] = g_palette[src[x]];
    }

    /* ---------- 2. 上传到 SDL Texture ---------- */
    SDL_UpdateTexture(g_texture, nullptr, pixels, NES_W * sizeof(uint32_t));

    /* ---------- 3. 渲染（整数缩放） ---------- */
    SDL_RenderClear(g_renderer);
    SDL_RenderCopy(g_renderer, g_texture, nullptr, nullptr);
    SDL_RenderPresent(g_renderer);

    /* ---------- 4. 处理 SDL 事件（退出/最小化等） ---------- */
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_QUIT) {
            main_quit();
        }
    }
}

extern "C" void osd_getvideoinfo(vidinfo_t *info) {
    info->default_width  = NES_W;
    info->default_height = NES_H;
    info->driver         = nullptr;
}

/* ═══════════════════════════════════════════════════
 * 音频接口
 * ═══════════════════════════════════════════════════ */
extern "C" void osd_getsoundinfo(sndinfo_t *info) {
    info->sample_rate = AUDIO_SAMPLE_RATE;
    info->bps         = 16;
}

extern "C" int osd_init_sound(void) {
    SDL_AudioSpec want{}, got{};
    want.freq     = AUDIO_SAMPLE_RATE;
    want.format   = AUDIO_S16SYS;
    want.channels = 2;
    want.samples  = AUDIO_BUF_SAMPLES;
    want.callback = sdl_audio_callback;
    want.userdata = nullptr;

    g_audio_dev = SDL_OpenAudioDevice(nullptr, 0, &want, &got, 0);
    if (!g_audio_dev) {
        fprintf(stderr, "[OSD] SDL_OpenAudioDevice failed: %s\n", SDL_GetError());
        return -1;
    }
    SDL_PauseAudioDevice(g_audio_dev, 0);   /* 开始播放 */
    printf("[OSD] Audio: %d Hz, %d ch, buf=%d\n", got.freq, got.channels, got.samples);
    return 0;
}

extern "C" void osd_setsound(void (*playfunc)(void *buf, int len)) {
    g_audio_cb = playfunc;
}

extern "C" void osd_stopsound(void) {
    if (g_audio_dev) SDL_PauseAudioDevice(g_audio_dev, 1);
}

extern "C" void osd_writesound(void *stream, int len) { (void)stream; (void)len; }

/* ═══════════════════════════════════════════════════
 * 定时器接口（SIGALRM）
 * ═══════════════════════════════════════════════════ */
extern "C" int osd_installtimer(int freq, void *func, int funcsize,
                                void *counter, int countersize) {
    (void)funcsize; (void)counter; (void)countersize;
    g_timer_func = (void (*)(void))func;

    struct sigaction sa{};
    sa.sa_handler = sigalrm_handler;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGALRM, &sa, nullptr);

    struct itimerval tv{};
    long interval_us = 1000000L / freq;
    tv.it_interval.tv_sec  = 0;
    tv.it_interval.tv_usec = interval_us;
    tv.it_value = tv.it_interval;
    setitimer(ITIMER_REAL, &tv, nullptr);

    printf("[OSD] Timer: %d Hz (interval %ld µs)\n", freq, interval_us);
    return 0;
}

/* ═══════════════════════════════════════════════════
 * 输入接口
 * ═══════════════════════════════════════════════════ */
extern "C" void osd_getinput(void) {
    SDL_PumpEvents();
    const uint8_t *keys = SDL_GetKeyboardState(nullptr);

    int data = 0;
    if (keys[SDL_SCANCODE_Z])           data |= INP_PAD_A;
    if (keys[SDL_SCANCODE_X])           data |= INP_PAD_B;
    if (keys[SDL_SCANCODE_RSHIFT])      data |= INP_PAD_SELECT;
    if (keys[SDL_SCANCODE_RETURN])      data |= INP_PAD_START;
    if (keys[SDL_SCANCODE_UP])          data |= INP_PAD_UP;
    if (keys[SDL_SCANCODE_DOWN])        data |= INP_PAD_DOWN;
    if (keys[SDL_SCANCODE_LEFT])        data |= INP_PAD_LEFT;
    if (keys[SDL_SCANCODE_RIGHT])       data |= INP_PAD_RIGHT;

    /* ESC 退出 */
    if (keys[SDL_SCANCODE_ESCAPE])      main_quit();

    g_joypad.data = data;
}

extern "C" void osd_getmouse(int *x, int *y, int *btn) { *x=0; *y=0; *btn=0; }

/* ═══════════════════════════════════════════════════
 * ROM 文件接口（直接读本地文件）
 * ═══════════════════════════════════════════════════ */
extern "C" int osd_rom_open(const char *path) {
    if (g_rom_file) { fclose(g_rom_file); g_rom_file = nullptr; }
    g_rom_file = fopen(path, "rb");
    return g_rom_file ? 0 : -1;
}

extern "C" int osd_rom_read(void *dst, int len) {
    if (!g_rom_file || !dst || len <= 0) return -1;
    return (int)fread(dst, 1, len, g_rom_file);
}

extern "C" void osd_rom_close(void) {
    if (g_rom_file) { fclose(g_rom_file); g_rom_file = nullptr; }
}

extern "C" char *osd_getromdata(void) {
    /* 不使用预加载模式，返回 NULL 让 nes_rom.c 用 osd_rom_open 流式读取 */
    return nullptr;
}

extern "C" void osd_release_romdata(void) {
    if (global_rom_data) { free(global_rom_data); global_rom_data = nullptr; }
}

/* ═══════════════════════════════════════════════════
 * 杂项接口
 * ═══════════════════════════════════════════════════ */
extern "C" int  osd_gettime(void)                   { return (int)(millis()); }
extern "C" int  osd_makesnapname(char *, int)        { return 0; }
extern "C" void osd_togglefullscreen(int)            {}
extern "C" void osd_initvideo(int *lines)            { *lines = NES_H; }
extern "C" void osd_shutdownvideo(void)              {}
extern "C" void osd_setscreen(int,int,int,int)       {}

extern "C" char *osd_newextension(char *str, char *ext) {
    char *dot = strrchr(str, '.');
    if (dot) strcpy(dot, ext);
    return str;
}

extern "C" void osd_fullname(char *full, const char *shortname) {
    strcpy(full, shortname);
}

/* ═══════════════════════════════════════════════════
 * 菜单（Linux 版：直接从命令行参数获取 ROM）
 * ═══════════════════════════════════════════════════ */
static const char *g_rom_path = nullptr;

extern "C" int show_menu(void) {
    /* Linux 版无菜单，ROM 路径由 osd_main 的 argv 传入 */
    return 0;
}

extern "C" const char *get_selected_game(void) {
    return g_rom_path ? g_rom_path : "game.nes";
}

/* ═══════════════════════════════════════════════════
 * OSD 初始化 / 销毁
 * ═══════════════════════════════════════════════════ */
extern "C" int osd_init(void) {
    printf("[OSD] Initializing SDL2...\n");

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) < 0) {
        fprintf(stderr, "[OSD] SDL_Init failed: %s\n", SDL_GetError());
        return -1;
    }

    g_window = SDL_CreateWindow(
        "NES Emulator (Nofrendo)",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
        NES_W * SCALE, NES_H * SCALE,
        SDL_WINDOW_SHOWN
    );
    if (!g_window) {
        fprintf(stderr, "[OSD] SDL_CreateWindow failed: %s\n", SDL_GetError());
        return -1;
    }

    g_renderer = SDL_CreateRenderer(g_window, -1,
                     SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!g_renderer) {
        /* 回退到软件渲染 */
        g_renderer = SDL_CreateRenderer(g_window, -1, SDL_RENDERER_SOFTWARE);
    }
    if (!g_renderer) {
        fprintf(stderr, "[OSD] SDL_CreateRenderer failed: %s\n", SDL_GetError());
        return -1;
    }

    SDL_RenderSetLogicalSize(g_renderer, NES_W, NES_H);

    g_texture = SDL_CreateTexture(g_renderer,
                    SDL_PIXELFORMAT_ARGB8888,
                    SDL_TEXTUREACCESS_STREAMING,
                    NES_W, NES_H);
    if (!g_texture) {
        fprintf(stderr, "[OSD] SDL_CreateTexture failed: %s\n", SDL_GetError());
        return -1;
    }

    /* 注册手柄 */
    g_joypad.type = INP_JOYPAD0;
    g_joypad.data = 0;
    input_register(&g_joypad);

    /* 初始化音频 */
    if (osd_init_sound() != 0)
        fprintf(stderr, "[OSD] Audio init failed (continuing without sound)\n");

    printf("[OSD] SDL2 initialized. Window: %dx%d (scale %dx)\n",
           NES_W * SCALE, NES_H * SCALE, SCALE);
    return 0;
}

extern "C" void osd_shutdown(void) {
    /* 停止定时器 */
    struct itimerval tv{};
    setitimer(ITIMER_REAL, &tv, nullptr);

    if (g_audio_dev) {
        SDL_CloseAudioDevice(g_audio_dev);
        g_audio_dev = 0;
    }
    if (g_texture)  { SDL_DestroyTexture(g_texture);   g_texture  = nullptr; }
    if (g_renderer) { SDL_DestroyRenderer(g_renderer); g_renderer = nullptr; }
    if (g_window)   { SDL_DestroyWindow(g_window);     g_window   = nullptr; }
    SDL_Quit();
}

/* ═══════════════════════════════════════════════════
 * 主入口（由 nofrendo_main → osd_main 调用）
 * ═══════════════════════════════════════════════════ */
extern "C" int osd_main(int argc, char *argv[]) {
    /* 解析 ROM 路径：最后一个不以 '-' 开头的参数 */
    const char *rom = nullptr;
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] != '-') rom = argv[i];
    }
    if (!rom) {
        fprintf(stderr, "Usage: %s [options] <rom.nes>\n", argv[0]);
        return -1;
    }
    g_rom_path = rom;
    printf("[OSD] ROM: %s\n", rom);

    return main_loop(rom, system_nes);
}

/* ═══════════════════════════════════════════════════
 * main()
 * ═══════════════════════════════════════════════════ */
int main(int argc, char *argv[]) {
    return nofrendo_main(argc, argv);
}
