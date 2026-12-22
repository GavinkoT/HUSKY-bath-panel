#!/usr/bin/env python3
"""把 logic/core/heater_logic.{h,c} (狀態機) 與 logic/helpers.h (面板輔助) 合併成 ESPHome 可用的單一 C++ 標頭 logic/heater_logic_esphome.h。
用法 (在專案根目錄): python3 tools/make_header.py > logic/heater_logic_esphome.h
      (可選參數: <heater_logic.h> <heater_logic.c> <helpers.h>)"""
import re, sys, pathlib
_root = pathlib.Path(__file__).resolve().parent.parent
_args = sys.argv[1:4] if len(sys.argv) >= 4 else [str(_root / 'logic/core/heater_logic.h'), str(_root / 'logic/core/heater_logic.c'), str(_root / 'logic/helpers.h')]
h = open(_args[0], encoding='utf-8').read()
c = open(_args[1], encoding='utf-8').read()
helpers = open(_args[2], encoding='utf-8').read()
h = h.replace('#pragma once\n', '', 1)
c = c.replace('#include "heater_logic.h"\n', '', 1)
# C++ 不支援 array designated initializer: 改成依列舉順序的一般陣列
c = re.sub(r'static const uint8_t k_mode_outputs\[HEATER_MODE_COUNT\] = \{.*?\n\};',
           'static const uint8_t k_mode_outputs[HEATER_MODE_COUNT] = {\n'
           '    HEATER_OUT_RELAY0,  /* VENT */\n    HEATER_OUT_RELAY0,  /* HEAT */\n    HEATER_OUT_RELAY0,  /* COOL */\n'
           '    HEATER_OUT_RELAY0,  /* DRY  */\n    HEATER_OUT_RELAY0,  /* 24HR */\n};', c, flags=re.S)
# 單一翻譯單元: 所有對外函式改成 static inline, 避免多重定義
_pat = r'^(?!static)((?:bool|void|uint8_t|uint16_t|uint32_t)\s+heater_\w+\(|const char \*heater_\w+\()'
c = re.sub(_pat, r'static inline \1', c, flags=re.M)
h = re.sub(_pat, r'static inline \1', h, flags=re.M)
out = ('#pragma once\n// 自動產生, 請勿手改 (由 tools/make_header.py 從 logic/core/heater_logic.{h,c} 與 logic/helpers.h 合併)\n'
       '#include <stdbool.h>\n#include <stdint.h>\n#include <stdio.h>\n#include <string>\n#include <cmath>\n#include \"gh566_out.h\"\n\n'
       + h + '\n// ---------------- heater_logic.c ----------------\n' + c + '\n' + helpers)
sys.stdout.write(out)
