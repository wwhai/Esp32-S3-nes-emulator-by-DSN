# 第 7 篇：深入 Mapper 原理、接入点与排障

前面的文章已经多次提到 Mapper，但都刻意只讲到“够用”。这一篇专门把它讲深一点，因为 NES 模拟器里有一类问题，几乎绕不过 Mapper：

> 为什么简单游戏能跑，某些游戏却黑屏、花屏、卷轴异常，甚至运行几秒后卡死？

在这个仓库里，这类问题往往要沿着下面这条链路看：

```text
ROM header -> mapper_number -> mmclist -> mmc_create -> build_address_handlers
          -> mapXXX.c -> bank switching / mirroring / IRQ
```

## 1. 先把 Mapper 看成“卡带上的额外逻辑”

对 NES 来说，卡带不只是 ROM 芯片。很多卡带还会带自己的控制逻辑，用来解决几个核心问题：

- CPU 地址空间有限，如何访问更大的程序
- PPU 图块空间有限，如何切换更多图块数据
- 背景镜像方式如何切换
- 如何在特定扫描线附近触发 IRQ，做状态栏或复杂卷轴

这些额外逻辑，在模拟器里就抽象成 Mapper。

所以工程上可以把 Mapper 理解成：

- 它不负责整机主循环
- 它不负责平台显示或音频设备
- 它负责改变 CPU/PPU 看到的卡带地址映射和部分中断行为

## 2. 这个仓库如何从 ROM 里得到 Mapper 号

入口在 `src/nes_rom.c` 的 `rom_getheader()`。

它会：

- 读取 iNES header
- 从 `rom_type` 的高 4 位取低位 Mapper 编号
- 在 header 干净时，再结合 `mapper_hinybble` 的高 4 位组成完整 Mapper 号
- 同时解析镜像、trainer、电池存档等信息

然后在 `rom_load()` 里，它会立即做一件非常关键的检查：

- 调用 `mmc_peek(rominfo->mapper_number)`
- 如果当前仓库没有这个 Mapper 的实现，直接报 unsupported mapper

这一步的工程意义很大：

- 它把“ROM 读坏了”和“Mapper 不支持”这两类问题分开了
- 也说明 Mapper 支持情况是显式受 `mmclist.c` 控制的

## 3. 哪些 Mapper 真正被编进了系统

`src/mmclist.c` 干的事情非常直接：

- 声明一组 `extern mapintf_t mapX_intf`
- 把它们收进 `mappers[]` 数组

这意味着一个 Mapper 想“存在于系统中”，至少要满足两件事：

1. 有对应的 `mapXXX.c` 实现。
2. 它的 `mapXXX_intf` 被加进了 `mappers[]`。

所以当你遇到“源码里明明有 `map064.c`，但运行时还是说不支持”这种问题时，优先检查的就应该是 `mmclist.c` 是否真的把它列进去了。

## 4. `mapintf_t` 才是 Mapper 的真实接口面

`src/nes_mmc.h` 里定义的 `mapintf_t`，基本决定了一个 Mapper 能参与系统的哪些环节：

- `number`：Mapper 号
- `name`：名字
- `init()`：初始化
- `vblank()`：垂直消隐回调
- `hblank(int vblank)`：水平消隐相关回调
- `get_state()` / `set_state()`：存档状态相关
- `mem_read` / `mem_write`：接入 CPU 地址空间的读写处理器
- `sound_ext`：额外声音扩展

这说明 Mapper 在本仓库中并不是“一个任意执行的模块”，而是通过一组固定插槽接进系统。

理解这一点很重要，因为它让排障变得更结构化：

- 地址写入没进 Mapper，优先查 `mem_write`
- 扫描线 IRQ 没触发，优先查 `hblank`
- 存档状态恢复异常，优先查 `get_state` / `set_state`

## 5. `mmc_create()` 和 `mmc_reset()` 到底做了什么

`src/nes_mmc.c` 是 Mapper 框架的总入口。

### 5.1 `mmc_create()`

它会：

- 在 `mappers[]` 中按 `rominfo->mapper_number` 查找对应接口
- 分配 `mmc_t`
- 把 `mapintf_t` 和当前卡带 `rominfo_t` 绑到一起

如果找不到对应项，返回 `NULL`。这就是前面 unsupported mapper 的根本来源。

### 5.2 `mmc_reset()`

它会先做一组默认映射：

- `0x8000` 映射到起始 16KB PRG
- `0xC000` 映射到最后 16KB PRG
- `0x0000` 起映射首块 CHR
- 根据 header 设置默认镜像

然后才调用具体 Mapper 的 `init()`。

这个顺序很关键，因为它意味着：

- 默认“卡能起来”的最小映射先建立
- 具体 Mapper 再去覆盖或细化行为

## 6. Mapper 是怎么接进 CPU 地址空间的

光有 `mapintf_t` 还不够，关键在于它什么时候被真正挂进整机。

这一步在 `src/nes.c` 的 `build_address_handlers()` 里完成。处理顺序大致是：

1. 先装默认读写处理器。
2. 如果有扩展音频处理器，追加其 `mem_read` / `mem_write`。
3. 再把当前 Mapper 的 `mem_read` / `mem_write` 追加进去。
4. 最后对受保护区间补上保护处理器。

这件事解释了一个常见误区：

> Mapper 并不是神秘地“自己生效”，而是通过 CPU 地址空间读写表，显式接入系统。

所以当某个寄存器写入没有触发预期银行切换时，重点不是先怀疑 PPU，而是先确认：

- 这个地址范围是否真的被当前 Mapper 的 `mem_write` 覆盖
- `build_address_handlers()` 是否拿到了正确的 `mapintf_t`

## 7. 最简单的例子：Mapper 0 几乎是空壳

`src/map000.c` 非常有代表性，因为它几乎什么都不做：

- 没有初始化逻辑
- 没有 hblank / vblank 回调
- 没有额外的内存读写处理器

这正好说明一件事：

- 对于最简单卡带，默认映射已经足够
- 并不是所有 Mapper 都要写很复杂的状态机

所以调试时，如果 Mapper 0 的游戏都跑不起来，通常先别怀疑复杂 Mapper 机制，优先查更基础的问题：

- ROM 装载
- 默认 PRG/CHR 映射
- 视频输出
- 输入和定时器

## 8. 复杂例子：MMC3 为什么常常暴露真实问题

`src/map004.c` 对应的是 Mapper 4，也就是 MMC3。这类 Mapper 常被当作兼容性分水岭，因为它已经不只是简单切 bank。

从实现上看，它至少涉及四类事情：

### 8.1 命令寄存器与模式位

写 `0x8000` 时，它会更新 `command`、决定 `vrombase`，并根据 bit 6 改变某些 PRG bank 的固定位置。

这意味着同样是写 bank，MMC3 的结果并不是“简单把某块 ROM 填进去”，而是受当前模式位影响。

### 8.2 PRG / CHR 银行切换

写 `0x8001` 时，不同子命令会：

- 切 1KB CHR 页
- 切 8KB PRG 页
- 根据模式位决定这些页映射到哪个地址窗口

如果这里出错，常见症状包括：

- 画面局部正常但卷轴错乱
- 背景或精灵图块切换时出现花屏
- 某些场景或某些关卡突然异常

### 8.3 镜像控制

写 `0xA000` 时，MMC3 会在非四屏模式下修改镜像方式。

如果这部分有问题，往往不是“全黑”，而是：

- 卷轴接缝错位
- 名字表切换异常
- 某些状态栏或地图边缘行为不对

### 8.4 扫描线 IRQ

MMC3 最容易暴露问题的一段，是 `irq.latch`、`irq.counter`、`irq.enabled` 和 `map4_hblank()` 这一组逻辑。

`map4_hblank()` 会在非 vblank 且 PPU 启用时递减计数，并在条件满足时调用 `nes_irq()`。

如果这组逻辑不对，常见症状不是完全死机，而是：

- 状态栏抖动
- 分屏卷轴错位
- 某些游戏只有 HUD 区域异常

也正因为如此，MMC3 常被当作检验时序和 Mapper 正确性的典型样本。

## 9. 哪些症状最像 Mapper 问题

下面这些症状，高度值得优先怀疑 Mapper：

- 简单游戏正常，复杂游戏不正常
- 同一游戏开头正常，进场景后异常
- 画面不是全错，而是局部卷轴、图块或状态栏异常
- 某些游戏运行一段时间后才出错
- 只有特定 Mapper 号的 ROM 出问题

相反，下面这些症状通常优先查别处：

- 所有游戏都黑屏
- 所有游戏都没有输入
- 所有游戏都颜色不对
- 所有游戏速度都明显忽快忽慢

## 10. 一个实用的 Mapper 排障顺序

当你怀疑 Mapper 时，建议按这个顺序看：

### 第一步：确认 ROM header 解析出来的 Mapper 号

先看 `rom_getheader()` 之后拿到的 `rominfo->mapper_number` 是不是你预期的那个值。

如果这里就错了，后面所有分析都没有意义。

### 第二步：确认 `mmclist.c` 真的包含这个 Mapper

很多问题根本不是实现坏了，而是该接口对象没被注册进 `mappers[]`。

### 第三步：确认 `mmc_create()` 选中了正确的 `mapintf_t`

如果这里错了，后续地址写入、hblank 回调都会跑偏。

### 第四步：确认 `build_address_handlers()` 把它的 `mem_write` 接进去了

如果寄存器写入根本没进到 `mapXXX_write()`，银行切换当然不会发生。

### 第五步：针对具体 Mapper 看它的关键状态变量

例如 MMC3 就优先看：

- `command`
- `reg`
- `vrombase`
- `irq.counter`
- `irq.latch`
- `irq.enabled`

## 11. 最少侵入的日志落点建议

如果你要为排障加日志，尽量先加在这几个位置：

- `src/nes_rom.c`：打印解析出的 Mapper 号、PRG/CHR bank 数量
- `src/nes_mmc.c`：打印 `mmc_create()` 选中的 Mapper 名称
- `src/nes.c`：确认 `build_address_handlers()` 已把 mapper handler 接入
- `src/map004.c` 这类具体实现：打印关键寄存器写入和 IRQ 计数变化

这类日志最有价值，因为它们正好覆盖“识别 -> 绑定 -> 接入 -> 运行”四个阶段。

## 12. 如果你要新增或修一个 Mapper，最稳的方式是什么

推荐工作顺序是：

1. 先确认 header 解析正确。
2. 先做最小可运行映射，再补高级行为。
3. 先把 PRG/CHR bank 切换做对，再碰 IRQ。
4. 先在一两款目标游戏上验证，再扩大 ROM 范围。
5. 最后再考虑 `get_state()` / `set_state()` 这类状态保存接口。

不要一开始就试图把所有边界行为一次写完。Mapper 调试最怕同时引入太多变量。

## 13. 一句最实用的收束

从移植和排障的角度，Mapper 可以压缩成一句判断：

> 当平台层已经基本跑通，而“只有部分 ROM 不正常”时，优先去看 Mapper；当连最简单 ROM 都不正常时，先别急着怪 Mapper。

如果你接下来要继续做平台 bring-up，回到：

- [05-porting-playbook.md](05-porting-playbook.md)

如果你接下来在查真实故障，配合：

- [06-debugging-and-performance.md](06-debugging-and-performance.md)

如果你接下来准备做远程双人、掉线恢复或联机重同步，再看：

- [08-netplay-design.md](08-netplay-design.md)