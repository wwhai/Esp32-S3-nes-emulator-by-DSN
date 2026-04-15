# NES 模拟器移植指南系列

这组文章不是泛泛而谈的“模拟器原理介绍”，而是围绕这个仓库本身来写：

- 核心模拟器代码在 `src/`
- ESP32-S3 平台实现集中在 `src/osd.cpp` 和 `examples/Dsn_nes_Emulator/`
- Linux/SDL2 参考移植在 `linux/`

目标读者分三类：

1. 只知道 `.nes` 文件能运行，但不知道模拟器内部怎么组织的人。
2. 看得懂 C/C++，想把这套 NES 模拟器移植到自己的板卡、RTOS 或桌面平台的人。
3. 已经能跑起来，但想系统理解定时、图像、音频、输入、Mapper 分层的人。

## 合集版

如果你想直接发给别人一篇完整教程，而不是一组连载，先看这里：

- [00-complete-guide.md](00-complete-guide.md)：把整个系列压缩成一篇更偏博客发布稿风格、对零基础更友好的总教程。

## 阅读顺序

### 第 1 篇：先建立 NES 的最小知识模型

文件：[01-nes-basics.md](01-nes-basics.md)

你会看到：

- CPU / PPU / APU / Mapper 各自负责什么
- `.nes` 文件为什么不只是一个“二进制程序”
- 一帧画面、一个手柄读周期、一次银行切换分别意味着什么
- 这些概念在本仓库分别落在哪些源码文件里

### 第 2 篇：再理解这个仓库是怎么分层的

文件：[02-repo-architecture.md](02-repo-architecture.md)

你会看到：

- 从 `nofrendo_main()` 到 `nes_emulate()` 的主调用链
- 为什么说真正的可移植边界是 `src/osd.h`
- `src/nes.c`、`src/nes_rom.c`、`src/nes_ppu.c`、`src/nes_apu.c`、`src/nes_mmc.c` 各自在系统中的位置
- 移植时哪些文件应该动，哪些尽量不要动

### 第 3 篇：看 ESP32-S3 版本是怎么把核心落到硬件上的

文件：[03-esp32-port-in-practice.md](03-esp32-port-in-practice.md)

你会看到：

- `examples/Dsn_nes_Emulator/Dsn_nes_Emulator.ino` 的启动流程
- `examples/Dsn_nes_Emulator/hw_config.h` 的板级配置角色
- `src/osd.cpp` 如何实现菜单、视频、音频、定时器、ROM 读取和输入采集
- 为什么这个文件既像驱动层，又像平台胶水层

### 第 4 篇：用 Linux/SDL2 端口当成“标准参考答案”

文件：[04-linux-sdl-port.md](04-linux-sdl-port.md)

你会看到：

- `linux/Makefile` 是如何把核心代码和平台代码重新拼装在一起的
- `linux/osd_linux.cpp` 覆盖了 `osd.h` 的哪些接口
- `linux/linux_compat.h`、`linux/mem_shim_linux.c`、`linux/osd_template.cpp` 为何能显著降低移植难度

### 第 5 篇：照着一份清单，把它移植到新平台

文件：[05-porting-playbook.md](05-porting-playbook.md)

你会得到：

- 一个由浅入深的 bring-up 路线图
- 一份最小可运行实现清单
- 视频、音频、输入、定时器、ROM I/O 的接线顺序
- 如何避免一上来就陷入“全都写了但不知道哪里错了”的状态

### 第 6 篇：调试、性能和常见坑

文件：[06-debugging-and-performance.md](06-debugging-and-performance.md)

你会看到：

- 黑屏、花屏、无声、按键错乱、偶发卡死等症状该怎么定位
- 哪些问题往往是时序错误，哪些问题往往是 Mapper 或 ROM 解析错误
- 在嵌入式平台上最值得优先优化的几个热点

### 第 7 篇：深入 Mapper 原理与排障

文件：[07-mapper-debugging.md](07-mapper-debugging.md)

你会看到：

- `nes_rom.c` 如何解析 Mapper 号
- `mmclist.c`、`nes_mmc.c`、`nes.c` 如何把 Mapper 接入 CPU/PPU/IRQ 系统
- 为什么 Mapper 0 几乎是空壳，而 MMC3 会涉及银行切换、镜像和扫描线 IRQ
- 当“有些游戏正常、有些游戏不正常”时，应该怎么更快定位

### 第 8 篇：网络联机设计与实现原理

文件：[08-netplay-design.md](08-netplay-design.md)

你会看到：

- 为什么模拟器联机的本质是同步输入和状态，而不是同步画面
- 帧同步、回滚、状态同步各自适合什么阶段
- 在这个仓库里，`osd_getinput()`、`osd_installtimer()`、`nesstate.c` 为什么是最关键的联机接入点
- 为什么首版 netplay 最推荐从固定输入延迟的 lockstep 做起

## 推荐的阅读方式

如果你是第一次碰 NES 模拟器：

1. 先看第 1 篇和第 2 篇，把术语和分层建立起来。
2. 再看第 4 篇，先从 Linux 参考实现理解“一个端口应该长什么样”。
3. 最后带着第 5 篇清单去做自己的平台移植。

如果你已经在做嵌入式移植：

1. 先看第 2 篇，明确哪些文件不要乱改。
2. 再看第 3 篇和第 4 篇，对比 ESP32 与 Linux 两个端口的职责边界。
3. 然后直接按第 5 篇的最小步骤起板。

如果你遇到具体问题：

- 图像相关，重点回看第 1、2、3、6 篇。
- 音频相关，重点回看第 2、3、4、6 篇。
- 定时器、掉帧、速度不稳，重点回看第 2、4、5、6 篇。
- 某些游戏能跑、某些游戏不能跑，重点回看第 1、2、6 篇中的 Mapper 和 ROM 解析部分。
- 如果你已经判断问题高度像 Mapper，再直接看第 7 篇。
- 如果你准备做联机、远程双人或掉线重同步，重点回看第 2、4、6、8 篇。

## 这组文章的核心判断

移植这类老主机模拟器，最重要的不是“会不会写驱动”，而是先把边界认清：

- 模拟器核心负责“正确性”
- 平台层负责“把结果按时、按格式送到设备上”

在这个仓库里，边界主要体现在三处：

- `src/osd.h`：平台抽象接口
- `src/vid_drv.h`：视频驱动相关约定
- `src/mem_shim.c` / `linux/mem_shim_linux.c`：内存分配适配

理解了这三处，再去看平台实现，很多事情就不再是“玄学调试”，而是可拆解、可验证的工程问题。