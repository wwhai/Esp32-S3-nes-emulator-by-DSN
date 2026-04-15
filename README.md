# NES 模拟器移植参考仓库

这是我基于 Espressif `esp32-nesemu` / Nofrendo 路线 fork 出来的一个仓库，但当前 fork 的重点已经不是“如何做一台物理设备”，而是“如何理解、整理和移植这套 NES 模拟器代码”。

这个仓库当前主要服务于几件事：

- 研究模拟器核心与平台层的分层方式
- 为新的板卡、RTOS 或桌面系统提供移植参考
- 保留一个真实可运行的 ESP32-S3 后端作为嵌入式样本
- 提供 Linux/SDL2 参考端口，方便先在桌面环境验证流程
- 沉淀一套从零开始的中文移植教程

上游项目： https://github.com/espressif/esp32-nesemu/tree/master/components/nofrendo

[![Platform: ESP32](https://img.shields.io/badge/Platform-ESP32--S3-blue)](https://www.espressif.com/)

## 这个仓库现在是做什么的

如果你是第一次点进来，最重要的判断是：

> 这是一个以“移植、代码结构和参考实现”为主的 fork，而不是一个以硬件装配说明为主的项目首页。

它更适合下面几类读者：

- 想把这套 NES 模拟器移植到别的 MCU、RTOS 或操作系统的人
- 想理解模拟器核心如何和视频、音频、输入、ROM I/O、定时器解耦的人
- 想先在 Linux 桌面上跑通，再回到嵌入式平台 bring-up 的人
- 想系统学习 NES 模拟器移植流程的人

## 这个 fork 不再把什么放在首页重点

和原作者的 README 不同，这里不再把下面这些内容作为首页重点：

- 物理设备装配流程
- 硬件连线表与 BOM 展示
- 外部视频、赞助或其他项目推广

这些内容不是完全无关，只是它们不再是这个 fork 最想表达的目标。

对这个 fork 来说，更重要的是：

- 哪些文件属于模拟器核心
- 哪些文件属于平台实现
- 哪一层才是可移植边界
- 应该从哪里开始读代码、跑代码和做移植

## 当前最值得关注的内容

如果你的目标是移植，这个仓库里最值得先看的不是硬件，而是下面这些内容：

- `linux/`：Linux/SDL2 参考端口
- `linux/osd_template.cpp`：新平台移植模板
- `linux/linux_compat.h`：兼容层示例
- `linux/mem_shim_linux.c`：内存适配示例
- `docs/nes-porting-series/`：由浅入深的中文教程系列
- `PORTING_GUIDE.md`：单文件版移植说明
- `tools/extract_tiles.py`：CHR 图块提取与可视化工具

ESP32 示例仍然保留，但在这个 fork 中，它更像一个“现成的嵌入式后端样本”，而不是 README 的主角。

## 仓库结构

- `src/`：Nofrendo 核心代码，以及当前 ESP32 平台实现
- `examples/Dsn_nes_Emulator/`：Arduino 示例入口、板级配置、控制器初始化
- `linux/`：Linux/SDL2 参考端口、兼容头、内存适配、移植模板
- `docs/nes-porting-series/`：中文系列文章，从 NES 基础到移植落地
- `tools/`：辅助工具与测试资源

## 先记住这个项目的可移植边界

如果你只想先记一个结论，请记这个：

> 这套代码的移植重点，不是去大改 `src/` 里的模拟器核心，而是围绕平台抽象接口，把视频、音频、输入、ROM I/O 和定时器重新接到你的平台上。

这个仓库里最核心的边界主要在：

- `src/osd.h`
- `src/vid_drv.h`
- `src/mem_shim.c` 及其替代实现

从调用链看，比较值得把握的是：

```text
平台入口
  -> nofrendo_main()
  -> osd_main()
  -> main_loop()
  -> internal_insert()
  -> nes_emulate()
```

而从模块划分看，最重要的核心文件通常是：

- `src/nes.c`：整机调度与时序
- `src/nes_rom.c`：iNES 解析与 ROM 装载
- `src/nes_ppu.c`：视频状态与渲染逻辑
- `src/nes_apu.c`：音频合成
- `src/nes_mmc.c` 和 `src/map*.c`：Mapper 系统
- `src/nesinput.c`：手柄协议封装

## 为什么推荐先看 Linux/SDL2 端口

如果你的目标是“做移植”，通常最稳的起点不是直接看 ESP32 硬件代码，而是先看 `linux/`：

- 它更少受到具体外设驱动的干扰
- 它更容易看清 `osd.h` 这层接口到底要做什么
- 它更适合先在桌面上验证 ROM 装载、画面、输入、音频和主循环是否正确

对很多开发者来说，比较稳的顺序往往是：

1. 先看 Linux 参考端口理解结构。
2. 再对照 ESP32 实现理解嵌入式平台约束。
3. 最后再写自己的平台后端。

## 推荐阅读顺序

如果你是第一次接触这个仓库，建议按这个顺序读：

1. [docs/nes-porting-series/00-complete-guide.md](docs/nes-porting-series/00-complete-guide.md)
2. [docs/nes-porting-series/01-nes-basics.md](docs/nes-porting-series/01-nes-basics.md)
3. [docs/nes-porting-series/02-repo-architecture.md](docs/nes-porting-series/02-repo-architecture.md)
4. [docs/nes-porting-series/04-linux-sdl-port.md](docs/nes-porting-series/04-linux-sdl-port.md)
5. [docs/nes-porting-series/05-porting-playbook.md](docs/nes-porting-series/05-porting-playbook.md)

如果你已经在排查兼容性、时序或联机问题，再继续看：

1. [docs/nes-porting-series/06-debugging-and-performance.md](docs/nes-porting-series/06-debugging-and-performance.md)
2. [docs/nes-porting-series/07-mapper-debugging.md](docs/nes-porting-series/07-mapper-debugging.md)
3. [docs/nes-porting-series/08-netplay-design.md](docs/nes-porting-series/08-netplay-design.md)

## 文档入口

- 中文系列文章索引： [docs/nes-porting-series/README.md](docs/nes-porting-series/README.md)
- 合集版总教程： [docs/nes-porting-series/00-complete-guide.md](docs/nes-porting-series/00-complete-guide.md)
- 单文件版移植文档： [PORTING_GUIDE.md](PORTING_GUIDE.md)

## Linux 参考端口快速开始

如果你只是想先把代码跑起来、验证核心和平台边界，优先试 Linux 参考端口。

前提：系统里已经安装 SDL2 开发包。

```bash
cd linux
make
./nes_emu /path/to/your/game.nes
```

也可以使用 Makefile 提供的运行方式：

```bash
cd linux
make run ROM=/path/to/your/game.nes
```

这条路径的意义不是“Linux 是最终目标平台”，而是它最适合先确认：

- ROM 读取正常
- 画面链路正常
- 输入映射正常
- 音频和主循环节奏基本正常

## ESP32 示例在这个仓库中的角色

`examples/Dsn_nes_Emulator/` 和 `src/osd.cpp` 仍然保留着完整的 ESP32-S3 实现，但在这个 fork 中，它更像：

- 一个已经存在的嵌入式后端样本
- 一个帮助你理解硬件平台约束的参考实现
- 一个和 Linux 端口对照阅读的对象

如果你只是为了“理解移植”，不必先从硬件连线开始。

如果你确实需要看 ESP32 板级配置，可以先看：

- `examples/Dsn_nes_Emulator/hw_config.h`
- `examples/Dsn_nes_Emulator/Dsn_nes_Emulator.ino`
- `src/osd.cpp`

## 适合拿这个仓库做什么

你可以把这个仓库当成下面几类工作的起点：

- 把 Nofrendo 系模拟器移植到新平台
- 学习模拟器核心和平台抽象如何拆分
- 先在 Linux 桌面上跑通，再迁移到嵌入式系统
- 研究 NES 的 PPU、APU、Mapper 和输入协议在工程中的落点

## 致谢

这个仓库建立在 Espressif `esp32-nesemu` 与 Nofrendo 的基础上；本 fork 当前更偏向移植研究、架构整理和参考实现沉淀。

如果你想要一个“如何做硬件成品”的首页，这份 README 已经不是那个方向；如果你想要一个“如何理解并移植这套代码”的起点，那么这里就是为这个目的重写的。
