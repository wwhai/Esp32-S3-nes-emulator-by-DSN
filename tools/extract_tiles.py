"""
NES ROM CHR-ROM 图块提取工具
===========================
从 iNES (.nes) 格式 ROM 中提取所有图块，保存为 PNG 图集。

用法:
    python extract_tiles.py <rom.nes> [output_dir] [palette_index]

参数:
    rom.nes        : NES ROM 文件路径
    output_dir     : 输出目录（默认与 ROM 同目录下的 <rom名>_tiles/ 文件夹）
    palette_index  : 使用哪组调色板 (0-7，默认输出全部 8 种)

依赖:
    pip install Pillow
"""

import sys
import struct
import math
from pathlib import Path

try:
    from PIL import Image
except ImportError:
    print("请先安装 Pillow: pip install Pillow")
    sys.exit(1)


# ─────────────────────────────────────────────────────────────────
# NES 标准调色板（64色，NTSC）
# 与 src/nes_pal.c 中的 palette[][] 数组对应
# ─────────────────────────────────────────────────────────────────
NES_PALETTE = [
    (0x75, 0x75, 0x75), (0x27, 0x1B, 0x8F), (0x00, 0x00, 0xAB), (0x47, 0x00, 0x9F),
    (0x8F, 0x00, 0x77), (0xAB, 0x00, 0x13), (0xA7, 0x00, 0x00), (0x7F, 0x0B, 0x00),
    (0x43, 0x2F, 0x00), (0x00, 0x47, 0x00), (0x00, 0x51, 0x00), (0x00, 0x3F, 0x17),
    (0x1B, 0x3F, 0x5F), (0x00, 0x00, 0x00), (0x00, 0x00, 0x00), (0x00, 0x00, 0x00),
    (0xBC, 0xBC, 0xBC), (0x00, 0x73, 0xEF), (0x23, 0x3B, 0xEF), (0x83, 0x00, 0xF3),
    (0xBF, 0x00, 0xBF), (0xE7, 0x00, 0x5B), (0xDB, 0x2B, 0x00), (0xCB, 0x4F, 0x0F),
    (0x8B, 0x73, 0x00), (0x00, 0x97, 0x00), (0x00, 0xAB, 0x00), (0x00, 0x93, 0x3B),
    (0x00, 0x83, 0x8B), (0x00, 0x00, 0x00), (0x00, 0x00, 0x00), (0x00, 0x00, 0x00),
    (0xFF, 0xFF, 0xFF), (0x3F, 0xBF, 0xFF), (0x5F, 0x97, 0xFF), (0xA7, 0x8B, 0xFD),
    (0xF7, 0x7B, 0xFF), (0xFF, 0x77, 0xB7), (0xFF, 0x77, 0x63), (0xFF, 0x9B, 0x3B),
    (0xF3, 0xBF, 0x3F), (0x83, 0xD3, 0x13), (0x4F, 0xDF, 0x4B), (0x58, 0xF8, 0x98),
    (0x00, 0xEB, 0xDB), (0x00, 0x00, 0x00), (0x00, 0x00, 0x00), (0x00, 0x00, 0x00),
    (0xFF, 0xFF, 0xFF), (0xAB, 0xE7, 0xFF), (0xC7, 0xD7, 0xFF), (0xD7, 0xCB, 0xFF),
    (0xFF, 0xC7, 0xFF), (0xFF, 0xC7, 0xDB), (0xFF, 0xBF, 0xB3), (0xFF, 0xDB, 0xAB),
    (0xFF, 0xE7, 0xA3), (0xE3, 0xFF, 0xA3), (0xAB, 0xF3, 0xBF), (0xB3, 0xFF, 0xCF),
    (0x9F, 0xFF, 0xF3), (0x00, 0x00, 0x00), (0x00, 0x00, 0x00), (0x00, 0x00, 0x00),
]

# 8种常见调色板组合（每组4个NES调色盘索引，index 0 = 透明背景色）
PALETTES = [
    [0x0F, 0x30, 0x10, 0x00],  # 灰度
    [0x0F, 0x01, 0x21, 0x31],  # 蓝色系
    [0x0F, 0x06, 0x26, 0x36],  # 红色系
    [0x0F, 0x09, 0x29, 0x39],  # 绿色系
    [0x0F, 0x07, 0x17, 0x27],  # 棕色系
    [0x0F, 0x02, 0x12, 0x22],  # 深蓝系
    [0x0F, 0x11, 0x21, 0x31],  # 天蓝系
    [0x0F, 0x16, 0x26, 0x36],  # 橙红系
]


# ─────────────────────────────────────────────────────────────────
# iNES 文件格式解析
# 对应 src/nes_rom.c 中的 inesheader_t 结构体
# ─────────────────────────────────────────────────────────────────
INES_MAGIC = b"NES\x1a"
HEADER_SIZE = 16
TRAINER_SIZE = 512
PRG_BANK_SIZE = 16384   # 16KB
CHR_BANK_SIZE = 8192    # 8KB


def parse_ines_header(data: bytes) -> dict:
    """解析 iNES 文件头（16字节）"""
    if data[:4] != INES_MAGIC:
        raise ValueError(f"不是有效的 iNES 文件（魔数错误：{data[:4]}）")

    magic, prg_banks, chr_banks, flags6, flags7 = struct.unpack_from("4sBBBB", data, 0)
    reserved = data[8:16]

    mapper_lo = (flags6 >> 4) & 0x0F
    mapper_hi = (flags7 >> 4) & 0x0F if reserved == b'\x00' * 8 else 0
    mapper = mapper_lo | (mapper_hi << 4)

    has_trainer = bool(flags6 & 0x04)
    has_battery = bool(flags6 & 0x02)
    mirror = "垂直" if (flags6 & 0x01) else "水平"

    return {
        "prg_banks": prg_banks,
        "chr_banks": chr_banks,
        "mapper": mapper,
        "has_trainer": has_trainer,
        "has_battery": has_battery,
        "mirror": mirror,
        "flags6": flags6,
        "flags7": flags7,
    }


# ─────────────────────────────────────────────────────────────────
# CHR-ROM 图块解码
# 对应 src/nes_ppu.c 中的 draw_bgtile() 逻辑
#
# NES 图块存储格式（每个图块 16 字节）：
#
#   字节 0~7  ： Bit Plane 0（每行8像素的低位）
#   字节 8~15 ： Bit Plane 1（每行8像素的高位）
#
#   对于第 row 行，第 col 列（0=最左）的像素：
#     bit_pos   = 7 - col
#     bit_low   = (plane0[row] >> bit_pos) & 1
#     bit_high  = (plane1[row] >> bit_pos) & 1
#     color_idx = bit_low | (bit_high << 1)   # 0~3
# ─────────────────────────────────────────────────────────────────

def decode_tile(tile_bytes: bytes) -> list[list[int]]:
    """
    解码单个图块（16字节）为 8x8 的颜色索引数组。
    返回 pixels[行][列] = 0..3
    """
    assert len(tile_bytes) == 16, "图块数据必须是16字节"
    pixels = []
    for row in range(8):
        plane0 = tile_bytes[row]      # 低位平面
        plane1 = tile_bytes[row + 8]  # 高位平面
        row_pixels = []
        for col in range(8):
            bit_pos = 7 - col
            bit_low  = (plane0 >> bit_pos) & 1
            bit_high = (plane1 >> bit_pos) & 1
            color_idx = bit_low | (bit_high << 1)
            row_pixels.append(color_idx)
        pixels.append(row_pixels)
    return pixels


def decode_all_tiles(chr_data: bytes) -> list[list[list[int]]]:
    """解码 CHR-ROM 中的所有图块，返回图块列表"""
    total_tiles = len(chr_data) // 16
    tiles = []
    for i in range(total_tiles):
        tile_bytes = chr_data[i * 16 : i * 16 + 16]
        tiles.append(decode_tile(tile_bytes))
    return tiles


# ─────────────────────────────────────────────────────────────────
# 图块渲染（将颜色索引映射为 RGB 像素）
# ─────────────────────────────────────────────────────────────────

def render_tile(tile_pixels: list[list[int]], palette_indices: list[int]) -> Image.Image:
    """
    将图块颜色索引映射为 RGB 图像。
    palette_indices: 4个元素，每个是 NES_PALETTE 的索引（0~63）
    color_idx 0 视为透明（用棋盘格表示）
    """
    img = Image.new("RGBA", (8, 8))
    for row in range(8):
        for col in range(8):
            idx = tile_pixels[row][col]
            if idx == 0:
                # 颜色0 = 透明/背景，用棋盘格显示
                checker = ((row ^ col) & 1) * 128
                img.putpixel((col, row), (checker, checker, checker, 255))
            else:
                nes_color = palette_indices[idx] & 0x3F
                r, g, b = NES_PALETTE[nes_color]
                img.putpixel((col, row), (r, g, b, 255))
    return img


def build_tile_sheet(tiles: list, palette_indices: list[int],
                     cols: int = 16, scale: int = 3,
                     gap: int = 1) -> Image.Image:
    """
    将所有图块排列成图集（tile sheet）。
    cols    : 每行排多少个图块（默认16，对应CHR-ROM的两个pattern table各16列）
    scale   : 放大倍数（默认3x → 每个图块 24px）
    gap     : 图块间距（像素，原始尺寸）
    """
    if not tiles:
        raise ValueError("没有图块数据")

    tile_size = 8
    cell = tile_size + gap
    rows = math.ceil(len(tiles) / cols)

    sheet_w = cols * cell * scale
    sheet_h = rows * cell * scale
    sheet = Image.new("RGBA", (sheet_w, sheet_h), (40, 40, 40, 255))

    for i, tile_pixels in enumerate(tiles):
        row = i // cols
        col = i % cols
        tile_img = render_tile(tile_pixels, palette_indices)
        tile_img = tile_img.resize(
            (tile_size * scale, tile_size * scale),
            resample=Image.NEAREST
        )
        x = col * cell * scale
        y = row * cell * scale
        sheet.paste(tile_img, (x, y))

    return sheet


# ─────────────────────────────────────────────────────────────────
# 主函数
# ─────────────────────────────────────────────────────────────────

PALETTE_NAMES = ["灰度", "蓝色系", "红色系", "绿色系", "棕色系", "深蓝系", "天蓝系", "橙红系"]


def save_all_palettes(tiles: list, output_dir: Path, rom_stem: str, total_tiles: int):
    """为每种调色板各保存一张完整图集，以及每个 pattern table 的单独图片。"""
    for pal_idx, pal_indices in enumerate(PALETTES):
        pal_name = PALETTE_NAMES[pal_idx]
        print(f"  调色板 #{pal_idx} ({pal_name})...", end=" ", flush=True)

        # 完整图集
        sheet = build_tile_sheet(tiles, pal_indices, cols=16, scale=4, gap=1)
        sheet_path = output_dir / f"{rom_stem}_pal{pal_idx}_{pal_name}.png"
        sheet.save(sheet_path)

        # 按 pattern table 细分
        pt_paths = []
        if total_tiles >= 256:
            for pt_idx in range(total_tiles // 256):
                pt_tiles = tiles[pt_idx * 256 : (pt_idx + 1) * 256]
                pt_img = build_tile_sheet(pt_tiles, pal_indices, cols=16, scale=4, gap=1)
                pt_path = output_dir / f"{rom_stem}_pal{pal_idx}_pt{pt_idx}_{pal_name}.png"
                pt_img.save(pt_path)
                pt_paths.append(pt_path.name)

        print(f"完成 → {sheet_path.name}" + (f"  [{', '.join(pt_paths)}]" if pt_paths else ""))


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        sys.exit(1)

    rom_path = Path(sys.argv[1])
    # 第二个参数：输出目录（可选）
    output_dir = Path(sys.argv[2]) if len(sys.argv) > 2 else rom_path.parent / (rom_path.stem + "_tiles")
    # 第三个参数：指定单个调色板（可选，不填则输出全部8种）
    single_palette = int(sys.argv[3]) if len(sys.argv) > 3 else None

    if single_palette is not None and (single_palette < 0 or single_palette >= len(PALETTES)):
        print(f"调色板索引超范围，将输出全部（有效范围 0~{len(PALETTES)-1}）")
        single_palette = None

    # 读取 ROM
    rom_data = rom_path.read_bytes()
    header = parse_ines_header(rom_data)

    print("=" * 50)
    print(f"ROM 文件   : {rom_path.name}")
    print(f"PRG-ROM    : {header['prg_banks']} banks × 16KB = {header['prg_banks'] * 16}KB")
    print(f"CHR-ROM    : {header['chr_banks']} banks × 8KB  = {header['chr_banks'] * 8}KB")
    print(f"Mapper     : {header['mapper']}")
    print(f"镜像类型   : {header['mirror']}")
    print(f"电池存档   : {'是' if header['has_battery'] else '否'}")
    print(f"Trainer    : {'是' if header['has_trainer'] else '否'}")
    print("=" * 50)

    if header['chr_banks'] == 0:
        print("⚠  该 ROM 使用 CHR-RAM（无固定图块数据，图块在运行时动态生成）")
        print("   CHR-RAM 游戏（如 Mapper 1 的 Metroid）需在运行时转储 VRAM 才能获得图块。")
        sys.exit(0)

    # 定位 CHR-ROM 在文件中的偏移
    prg_start = HEADER_SIZE + (TRAINER_SIZE if header['has_trainer'] else 0)
    chr_start = prg_start + header['prg_banks'] * PRG_BANK_SIZE
    chr_end   = chr_start + header['chr_banks'] * CHR_BANK_SIZE
    chr_data  = rom_data[chr_start:chr_end]

    total_tiles = len(chr_data) // 16
    print(f"CHR偏移    : 0x{chr_start:05X} ~ 0x{chr_end:05X}")
    print(f"图块总数   : {total_tiles}  ({total_tiles // 256} 个完整 pattern table)")
    print("=" * 50)

    # 解码图块（只需解码一次）
    print("解码图块中...", end=" ", flush=True)
    tiles = decode_all_tiles(chr_data)
    print(f"完成（{len(tiles)} 个）\n")

    # 创建输出目录
    output_dir.mkdir(parents=True, exist_ok=True)
    print(f"输出目录   : {output_dir.resolve()}\n")

    if single_palette is not None:
        # 只输出指定调色板
        pal_name = PALETTE_NAMES[single_palette]
        print(f"生成调色板 #{single_palette} ({pal_name})...")
        pal_indices = PALETTES[single_palette]
        sheet = build_tile_sheet(tiles, pal_indices, cols=16, scale=4, gap=1)
        sheet_path = output_dir / f"{rom_path.stem}_pal{single_palette}_{pal_name}.png"
        sheet.save(sheet_path)
        print(f"已保存：{sheet_path.name}")
        if total_tiles >= 256:
            for pt_idx in range(total_tiles // 256):
                pt_tiles = tiles[pt_idx * 256 : (pt_idx + 1) * 256]
                pt_img = build_tile_sheet(pt_tiles, pal_indices, cols=16, scale=4, gap=1)
                pt_path = output_dir / f"{rom_path.stem}_pal{single_palette}_pt{pt_idx}_{pal_name}.png"
                pt_img.save(pt_path)
                print(f"  Pattern Table {pt_idx}: {pt_path.name}")
    else:
        # 输出全部 8 种调色板
        print(f"生成全部 {len(PALETTES)} 种调色板图集：")
        save_all_palettes(tiles, output_dir, rom_path.stem, total_tiles)

    print(f"\n全部完成！共 {len(PALETTES) if single_palette is None else 1} 种调色板。")


if __name__ == "__main__":
    main()
