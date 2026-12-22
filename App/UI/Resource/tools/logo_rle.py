#!/usr/bin/env python3
"""开机 Logo 的 A8 行程编码；与 App/UI/Common/LogoReveal.cpp 的 decode_logo() 一一对应。

LVGL 在 RGB565 上混色时把 alpha 舍入为 0..32 级，本格式直接保存级数，不透明显示时逐像素不变。
每字节一个令牌，按行优先贯穿整图，不在行尾断开：
  00nnnnnn  n+1 个全透明像素    01nnnnnn  n+1 个不透明像素
  1rrvvvvv  r+1 个 v 级像素（v 为 1..31，还原为 alpha = v * 8）
"""
from __future__ import annotations

import re

import convert_images_v9 as codec


def level(alpha: int) -> int:
    """复现 LVGL 9.6 RGB565 混色对 alpha 的舍入，含两端的直通阈值。"""
    return 0 if alpha <= 2 else 32 if alpha >= 253 else (alpha + 4) >> 3


def encode(alpha: bytes) -> bytes:
    """贪心编码：各类令牌长度上限内取最长行程，即为本格式最短输出。"""
    levels = [level(a) for a in alpha]
    result, position = bytearray(), 0
    while position < len(levels):
        value = levels[position]
        limit = 64 if value in (0, 32) else 4
        run = 1
        while run < limit and position + run < len(levels) and levels[position + run] == value:
            run += 1
        result.append(run - 1 if value == 0 else 0x40 | (run - 1) if value == 32 else 0x80 | (run - 1) << 5 | value)
        position += run
    return bytes(result)


def decode(data: bytes) -> bytes:
    """供生成时回读校验。"""
    result = bytearray()
    for token in data:
        if token & 0x80:
            result += bytes([(token & 31) * 8]) * ((token >> 5 & 3) + 1)
        else:
            result += bytes([255 if token & 0x40 else 0]) * ((token & 63) + 1)
    return bytes(result)


def render(images: list[codec.Image9]) -> str:
    """生成压缩零件。cf 标为 RAW_ALPHA：误当普通图片使用时 LVGL 拒绝解码，不会按 A8 越界读取。"""
    text = codec.C_HEADER
    for image in images:
        data = encode(image.data)
        text += f"""
static const LV_ATTRIBUTE_LARGE_CONST uint8_t {image.symbol}_map[] = {{
{codec.format_bytes(data, 32)}
}};

/* RLE：{len(image.data)} -> {len(data)} 字节，格式见 tools/logo_rle.py。 */
const lv_image_dsc_t {image.symbol} = {{
  .header = {{
    .magic = LV_IMAGE_HEADER_MAGIC,
    .cf = LV_COLOR_FORMAT_RAW_ALPHA,
    .flags = 0,
    .w = {image.w},
    .h = {image.h},
    .stride = {image.w},
    .reserved_2 = 0,
  }},
  .data_size = sizeof({image.symbol}_map),
  .data = {image.symbol}_map,
  .reserved = NULL,
  .reserved_2 = NULL,
}};
"""
    return text


def parse(text: str) -> list[bytes]:
    """从生成的 C 文本独立回读并解码全部零件。"""
    return [decode(codec.hex_bytes(body)) for body in re.findall(r'uint8_t \w+_map\[\] = \{(.*?)\};', text, re.S)]
