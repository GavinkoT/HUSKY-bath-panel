#!/usr/bin/env python3
"""把原 ESP-IDF 專案的 C 素材陣列 (背景 / ON 圖 / 遮罩) 轉成 PNG, 給 ESPHome 的 image: 使用。
用法: python3 tools/export_assets.py ../guition_panel_project/main assets"""
import re, sys, os
import numpy as np
from PIL import Image
src, out = sys.argv[1], sys.argv[2]
os.makedirs(out, exist_ok=True)
KEY565 = 0x07E0          # LV_COLOR_CHROMA_KEY (0x00FF00) 的 RGB565

def arrays(text):
    return {m.group(1): bytes(int(v, 16) for v in re.findall(r'0x([0-9A-Fa-f]{2})', m.group(2)))
            for m in re.finditer(r'static const uint8_t (\w+)\[\]\s*=\s*\{(.*?)\};', text, re.S)}

def dscs(text):
    return [(m.group(1), m.group(2), int(m.group(3)), int(m.group(4)), m.group(5))
            for m in re.finditer(r'const lv_img_dsc_t (\w+)\s*=\s*\{\s*\.header\s*=\s*\{\s*\.cf\s*=\s*(\w+),\s*\.w\s*=\s*(\d+),\s*\.h\s*=\s*(\d+)\s*\}.*?\.data\s*=\s*(\w+)\s*,?\s*\}', text, re.S)]

def rgb565(buf, w, h):
    a = np.frombuffer(buf, dtype='<u2')[:w * h].reshape(h, w).astype(np.uint32)
    rgb = np.dstack([((a >> 11) & 31) * 255 // 31, ((a >> 5) & 63) * 255 // 63, (a & 31) * 255 // 31]).astype(np.uint8)
    return a, rgb

done = []
for fn in ('panel_background.c', 'panel_on_assets.c', 'standby_assets.c', 'weather_assets.c', 'settings_assets.c'):
    text = open(os.path.join(src, fn), encoding='utf-8').read()
    arr = arrays(text)
    for name, cf, w, h, data in dscs(text):
        buf = arr[data]
        if cf == 'LV_IMG_CF_TRUE_COLOR':
            _, rgb = rgb565(buf, w, h)
            im = Image.fromarray(rgb, 'RGB')
        elif cf == 'LV_IMG_CF_TRUE_COLOR_CHROMA_KEYED':
            a, rgb = rgb565(buf, w, h)
            alpha = np.where(a == KEY565, 0, 255).astype(np.uint8)
            im = Image.fromarray(np.dstack([rgb, alpha]), 'RGBA')
        elif cf == 'LV_IMG_CF_TRUE_COLOR_ALPHA':      # 每像素 3 bytes: RGB565 (低位在前) + alpha
            raw = np.frombuffer(buf, dtype=np.uint8)[:w * h * 3].reshape(h, w, 3)
            a = raw[..., 0].astype(np.uint32) | (raw[..., 1].astype(np.uint32) << 8)
            rgb = np.dstack([((a >> 11) & 31) * 255 // 31, ((a >> 5) & 63) * 255 // 63, (a & 31) * 255 // 31]).astype(np.uint8)
            im = Image.fromarray(np.dstack([rgb, raw[..., 2]]), 'RGBA')
        elif cf == 'LV_IMG_CF_ALPHA_8BIT':
            alpha = np.frombuffer(buf, dtype=np.uint8)[:w * h].reshape(h, w)
            im = Image.fromarray(np.dstack([np.full((h, w, 3), 255, np.uint8), alpha]), 'RGBA')
        else:
            continue
        im.save(os.path.join(out, name + '.png'))
        done.append((name, cf.replace('LV_IMG_CF_', ''), w, h))
for d in done: print('%-18s %-26s %dx%d' % d)
