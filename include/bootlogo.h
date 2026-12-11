#pragma once
// ============================================================================
//  bootlogo.h —— 可替换的开机图片
//
//  图片放在 LittleFS 根目录 /boot.lbm，格式（LBM，XBM 位图 + 4 字节尺寸头）：
//      uint16 width  (小端)
//      uint16 height (小端)
//      ceil(width/8) * height 字节，每行按 8 像素一字节、低位在前
//  与 GUI::drawLBM() 完全一致的格式，可用 tools/img2lbm.py 从 PNG/JPG 转换。
//
//  规则：
//    - 文件不存在 → 一切保持原样（用固件内置的欢迎图）
//    - 图片任意尺寸（≤296x128），自动居中绘制
//    - 冷启动时显示并停留 1.2 秒；深睡唤醒不显示，不影响日常刷新
//    - 想临时关闭：NVS 键 "bootlogo" 置 0
// ============================================================================
#include <Arduino.h>

// 只把 /boot.lbm 画进显存（不刷新屏幕）。成功返回 true
bool bootlogo_draw();

// 画 + 全屏刷新 + 停留 holdMs 毫秒。没有可用图片返回 false
bool bootlogo_show(uint16_t holdMs);
