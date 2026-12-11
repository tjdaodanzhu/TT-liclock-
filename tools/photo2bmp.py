#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""photo2bmp.py —— 把任意图片转成 LiClock 4.2寸墨水屏照片页(cal420)用 BMP

默认输出 1bit 黑白 BMP（400x300 ≈15KB/张，LittleFS 960KB 分区放得下好几张）：
  · Bayer 8x8 有序抖动矩阵与固件 src/cal420.cpp 完全一致（黑=亮度<M*4+2），
    PC 转换效果与固件对 24bit 图现场抖动的效果一致
  · 4:3 居中裁切 → 最近邻 400x300
--24 输出 24bit BMP（≈360KB/张，仅 TF 卡用；固件两种都兼容渲染）。

用法（依赖 Pillow：pip install pillow）：
  python tools/photo2bmp.py a.jpg b.png          # -> data/photos/A.BMP ...
  python tools/photo2bmp.py --24 a.jpg           # 24bit（TF 卡路线）
  python tools/photo2bmp.py -o 某目录 a.jpg      # 指定输出目录
  python tools/photo2bmp.py --nocrop a.jpg       # 不居中裁切，直接拉伸

生成后在 VS Code：PlatformIO → General → Upload Filesystem Image（上传整个 data/）。
注意：该分区同时存设备 config.json 与天气缓存，data/config.json 必须随包带上，
否则上传文件系统镜像会清掉设备上已配好的 WiFi。
"""
import argparse
import os
import struct
import sys

try:
    from PIL import Image
except ImportError:
    sys.exit("缺少 Pillow：先执行  pip install pillow")

W, H = 400, 300
BAYER8 = (
     0, 32,  8, 40,  2, 34, 10, 42,
    48, 16, 56, 24, 50, 18, 58, 26,
    12, 44,  4, 36, 14, 46,  6, 38,
    60, 28, 52, 20, 62, 30, 54, 22,
     3, 35, 11, 43,  1, 33,  9, 41,
    51, 19, 59, 27, 49, 17, 57, 25,
    15, 47,  7, 39, 13, 45,  5, 37,
    63, 31, 55, 23, 61, 29, 53, 21)

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def prepare(path, nocrop):
    im = Image.open(path).convert("RGB")
    if not nocrop:
        if im.width * 3 > im.height * 4:      # 太宽 → 裁宽
            cw = im.height * 4 // 3
            x0 = (im.width - cw) // 2
            im = im.crop((x0, 0, x0 + cw, im.height))
        elif im.width * 3 < im.height * 4:    # 太高 → 裁高
            ch = im.width * 3 // 4
            y0 = (im.height - ch) // 2
            im = im.crop((0, y0, im.width, y0 + ch))
    return im.resize((W, H), Image.LANCZOS).convert("L")


def write_bmp1(im, path):
    px = im.load()
    rowbytes = ((W + 31) // 32) * 4           # 400px=50B，DWORD 补齐到 52B（与固件 rowSize 同口径）
    pixsize = rowbytes * H
    out = bytearray(b'BM' + struct.pack('<IHHI', 62 + pixsize, 0, 0, 62))
    out += struct.pack('<IiiHHIIiiII', 40, W, H, 1, 1, 0, pixsize, 0, 0, 2, 0)
    out += bytes([0, 0, 0, 0, 255, 255, 255, 0])   # 表项0=黑 表项1=白
    for y in range(H - 1, -1, -1):            # BMP 自底向上
        row = bytearray(rowbytes)             # bit=1→白(表项1)，bit=0→黑(表项0)
        base = (y & 7) * 8
        for x in range(W):
            th = BAYER8[base + (x & 7)] * 4 + 2
            if px[x, y] >= th:                # 与固件同判据：亮度<th 为黑
                row[x >> 3] |= 0x80 >> (x & 7)
        out += row
    with open(path, 'wb') as f:
        f.write(out)


def write_bmp24(im, path):
    px = im.load()
    rowbytes = ((W * 3 + 3) & ~3)
    pixsize = rowbytes * H
    out = bytearray(b'BM' + struct.pack('<IHHI', 54 + pixsize, 0, 0, 54))
    out += struct.pack('<IiiHHIIiiII', 40, W, H, 1, 24, 0, pixsize, 0, 0, 0, 0)
    for y in range(H - 1, -1, -1):
        row = bytearray(rowbytes)
        for x in range(W):
            g = px[x, y]
            row[x * 3:x * 3 + 3] = (g, g, g)
        out += row
    with open(path, 'wb') as f:
        f.write(out)


def main():
    ap = argparse.ArgumentParser(description='图片 → cal420 照片页 BMP', add_help=True)
    ap.add_argument('files', nargs='+', help='输入图片（jpg/png/...）')
    ap.add_argument('-o', '--outdir', default=os.path.join(ROOT, 'data', 'photos'),
                    help='输出目录（默认 data/photos/，随 Upload Filesystem Image 烧入）')
    ap.add_argument('--24', action='store_true', dest='b24', help='输出 24bit BMP（默认 1bit）')
    ap.add_argument('--nocrop', action='store_true', help='不做 4:3 居中裁切，直接拉伸')
    a = ap.parse_args()
    os.makedirs(a.outdir, exist_ok=True)
    # 参数可以是图片文件，也可以是文件夹（自动收全部常见图片，PowerShell 不展开通配符）
    exts = ('.jpg', '.jpeg', '.png', '.bmp', '.webp', '.gif')
    todo = []
    for p in a.files:
        if os.path.isdir(p):
            todo += sorted(os.path.join(p, f) for f in os.listdir(p)
                           if f.lower().endswith(exts))
            if not todo:
                print('文件夹里没有图片：', p)
        else:
            todo.append(p)
    for p in todo:
        im = prepare(p, a.nocrop)
        stem = os.path.splitext(os.path.basename(p))[0]
        out = os.path.join(a.outdir, stem + '.BMP')
        (write_bmp24 if a.b24 else write_bmp1)(im, out)
        print('%s -> %s  %d KB  %s' % (p, out, os.path.getsize(out) // 1024,
                                       '24bit' if a.b24 else '1bit Bayer'))
    if not a.b24:
        print('完成。VS Code → PlatformIO → Upload Filesystem Image 烧入（先确认 data/config.json 已填好 WiFi）')


if __name__ == '__main__':
    main()
