#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
img2lbm.py —— 把 PNG/JPG 转成 LiClock 墨水屏用的 /boot.lbm

格式（与 GUI::drawLBM / bootlogo 一致）：
    uint16 width  (小端)
    uint16 height (小端)
    ceil(width/8) * height 字节，逐行、每字节低位在前，1=黑

用法：
    pip install pillow
    python img2lbm.py logo.png                      # 输出 logo.lbm
    python img2lbm.py logo.png boot.lbm --width 296 --height 128
    python img2lbm.py logo.png --threshold 110      # 阈值更低=更多像素变黑
    python img2lbm.py logo.png --invert             # 黑白反转
    python img2lbm.py logo.png --stretch            # 强制拉伸到目标尺寸（默认等比居中）

把生成的 boot.lbm 放到设备 LittleFS 根目录（Web 文件管理器 http://设备IP/edit 上传），
冷启动/OOBE 欢迎页就会用它。
"""
import argparse
import struct
import sys

try:
    from PIL import Image, ImageOps
except ImportError:
    sys.exit("缺少 Pillow：先执行  pip install pillow")


def to_bitmap(img, width, height, stretch, threshold, invert):
    # 统一转灰度
    if img.mode != "L":
        img = img.convert("L")

    if stretch:
        canvas = img.resize((width, height), Image.LANCZOS)
    else:
        # 等比缩放到目标框内，再居中贴到白底画布
        ratio = min(width / img.width, height / img.height)
        w = max(1, int(img.width * ratio))
        h = max(1, int(img.height * ratio))
        thumb = img.resize((w, h), Image.LANCZOS)
        canvas = Image.new("L", (width, height), 255)
        canvas.paste(thumb, ((width - w) // 2, (height - h) // 2))

    if invert:
        canvas = ImageOps.invert(canvas)

    px = canvas.load()
    stride = (width + 7) // 8
    data = bytearray()
    for y in range(height):
        for bx in range(stride):
            b = 0
            for i in range(8):
                x = bx * 8 + i
                if x < width and px[x, y] < threshold:
                    b |= 1 << i
            data.append(b)
    return bytes(data)


def main():
    ap = argparse.ArgumentParser(description="PNG/JPG -> 墨水屏 .lbm")
    ap.add_argument("input")
    ap.add_argument("output", nargs="?")
    ap.add_argument("--width", type=int, default=296)
    ap.add_argument("--height", type=int, default=128)
    ap.add_argument("--threshold", type=int, default=128,
                    help="灰度阈值，低于该值算黑（默认 128）")
    ap.add_argument("--invert", action="store_true", help="黑白反转")
    ap.add_argument("--stretch", action="store_true", help="强制拉伸（默认等比居中）")
    args = ap.parse_args()

    if not (1 <= args.width <= 296 and 1 <= args.height <= 128):
        sys.exit("尺寸超出屏幕范围：宽<=296，高<=128")

    out = args.output
    if not out:
        base = args.input.rsplit(".", 1)[0]
        out = base + ".lbm"

    img = Image.open(args.input)
    data = to_bitmap(img, args.width, args.height, args.stretch, args.threshold, args.invert)
    with open(out, "wb") as f:
        f.write(struct.pack("<HH", args.width, args.height))
        f.write(data)

    print("已生成 %s  %dx%d  %d 字节" % (out, args.width, args.height, len(data) + 4))


if __name__ == "__main__":
    main()
