#!/bin/sh
# 一次跑完所有電腦端測試 (不需要 ESPHome / 實機)。在專案根目錄執行: sh tests/run_tests.sh
set -e
cd "$(dirname "$0")/.."
echo "== 1/5 匯流排序列器 + DET 策略";   g++ -std=c++17 -Wall -Wextra -Wno-misleading-indentation -o /tmp/husky_t1 tests/test_gh566.cpp && /tmp/husky_t1
echo "== 2/5 狀態機與面板輔助";          g++ -std=c++17 -Wall -Wextra -o /tmp/husky_t2 tests/test_header.cpp && /tmp/husky_t2
echo "== 3/5 螢幕擷取純函式";            g++ -std=c++17 -Wall -Wextra -o /tmp/husky_t3 tests/test_screenshot.cpp && /tmp/husky_t3
echo "== 4/5 標頭與產生檔同步";          python3 tools/make_header.py | diff -q - logic/heater_logic_esphome.h && echo "heater_logic_esphome.h 與來源一致"
echo "== 5/5 YAML 套件檢查";             python3 tests/check_yaml.py
echo "全部通過"
