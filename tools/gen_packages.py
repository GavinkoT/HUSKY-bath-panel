#!/usr/bin/env python3
"""產生 packages/03_ui_home.yaml、04_ui_settings.yaml、05_standby.yaml (畫面相關套件)。
用法 (在專案根目錄): python3 tools/gen_packages.py
畫面積木在 tools/ui_builders.py; 中文字型的字元清單由本檔依畫面與 logic/helpers.h 裡出現的字自動計算。"""
import re, sys, pathlib
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import ui_builders as u

ROOT = pathlib.Path(__file__).resolve().parent.parent
helpers = (ROOT / 'logic' / 'helpers.h').read_text(encoding='utf-8')
HDR = '# 自動產生 (tools/gen_packages.py) — 請修改 tools/ui_builders.py 或 tools/gen_packages.py 後重新產生, 不要直接改這個檔。\n'

def blocks(text):
    """把 script: 區段切成 {id: 區塊文字}"""
    pos = [(m.start(), m.group(1)) for m in re.finditer(r'^  - id: (\w+)', text, re.M)]
    out = {}
    for i, (a, name) in enumerate(pos):
        b = pos[i + 1][0] if i + 1 < len(pos) else len(text)
        out[name] = text[a:b]
    return out

S = blocks(u.scripts())

def images(names):
    t = 'image:\n'
    for id_, f, tr in u.IMAGES:
        if id_ in names:
            t += f'  - platform: file\n    file: assets/{f}.png\n    id: {id_}\n    type: RGB565\n    transparency: {tr}\n'
    return t

HOME_IMG = ['img_bg', 'img_vent_on', 'img_vent2_on', 'img_heat_on', 'img_heat_pre_on', 'img_heat_in_on', 'img_cool_on', 'img_dry_on',
            'img_light_on', 'img_stop_on', 'img_ion_on', 'img_up_on', 'img_down_on', 'img_wifi_mask', 'img_filter_mask',
            'img_txt_stop', 'img_txt_cool', 'img_txt_standby']
SETTINGS_IMG = ['img_tab_clock', 'img_tab_monitor', 'img_tab_info']
STANDBY_IMG = ['img_sb_bg', 'img_sb_drop', 'img_sb_thermo'] + [f'img_wx_{n}' for n in ['sun', 'partly', 'rain', 'wind', 'thunder', 'night', 'cloud']]

HOME_REFRESH = '''  - id: refresh_home_ui              # 首頁: 用圖片顯示 / 隱藏 (只在內容改變時更新)
    then:
      - lambda: |-
          const bool wait24 = hc_wait24(&g_hs);
          const bool cooling = heater_logic_cooling(&g_hs);
          const bool vent_on = g_hs.mode == HEATER_MODE_VENT;
          const bool heat_on = g_hs.mode == HEATER_MODE_HEAT;
          const bool cool_on = g_hs.mode == HEATER_MODE_COOL;
          const bool dry_on  = g_hs.mode == HEATER_MODE_DRY;
          const bool h24_on  = g_hs.mode == HEATER_MODE_24HR;
          const bool active  = g_hs.mode != HEATER_MODE_NONE;
          const bool standby = !active && heater_logic_standby_label(&g_hs);
          const bool vent2   = vent_on && g_hs.sub == HEATER_SUB_VENT_STRONG;
          const bool heat_in = heat_on && g_hs.sub == HEATER_SUB_HEAT_IN;       // 智能: 先沐浴前, 之後自動換沐浴中
          const bool heat_pre = heat_on && !heat_in;
          const bool fdue = hc_filter_due();
          const int wl = hc_wifi_level(wifi::global_wifi_component->is_connected(), wifi::global_wifi_component->wifi_rssi());
          char snap[64];
          snprintf(snap, sizeof snap, "%d%d%d%d%d%d%d%d%d%d%d%d%d%d%d", vent_on && !vent2, vent2, heat_on && !heat_in && !heat_pre, heat_pre, heat_in,
                   cool_on, dry_on, (int)g_hs.light, h24_on && !(wait24 && !id(blink_on)), active, cooling && id(blink_on), standby, heater_logic_ion_visible(&g_hs), fdue, wl);
          static std::string last_snap;
          if (snap != last_snap) {
            last_snap = snap;
            auto show = [](lv_obj_t *o, bool v) { if (v) lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); };
            show(id(w_vent_on), vent_on && !vent2);
            show(id(w_vent2_on), vent2);
            show(id(w_heat_on), heat_on && !heat_in && !heat_pre);
            show(id(w_heat_pre_on), heat_pre);
            show(id(w_heat_in_on), heat_in);
            show(id(w_cool_on), cool_on);
            show(id(w_dry_on), dry_on);
            show(id(w_light_on), g_hs.light);
            show(id(w_24_fill), h24_on && !(wait24 && !id(blink_on)));      // 24HR 智能等待: 圖示與倒數一起閃爍
            show(id(w_stop_on), active);
            show(id(w_ion_on), heater_logic_ion_visible(&g_hs));
            show(id(w_filter), fdue);
            show(id(w_txt_stop), (active && !cooling) || (!active && !standby));
            show(id(w_txt_cool), cooling && id(blink_on));
            show(id(w_txt_standby), standby);
            lv_obj_set_style_img_recolor(id(w_txt_stop), lv_color_hex(active ? 0xFFFFFF : 0xFF3429), 0);
            lv_obj_set_style_img_recolor(id(w_wifi), lv_color_hex(hc_wifi_color(wl)), 0);
          }
          static std::string last_time;
          const std::string tt = hc_time_text(&g_hs, id(blink_on));
          if (tt != last_time) {
            last_time = tt;
            lv_label_set_text(id(lbl_time), tt.c_str());
          }
'''

FONTS = '''# 字型: Noto Sans TC (建置時從 Google Fonts 下載, 需要網路)。字元清單由 tools/gen_packages.py 依畫面 / 輔助程式裡出現的字自動產生,
# 新增中文字串後請重新執行 gen_packages.py, 否則新字會顯示成空白。
font:
''' + ''.join(f'  - file:\n      type: gfonts\n      family: Noto Sans TC\n      weight: 700\n    id: font_c{sz}\n    size: {sz}\n    glyphs: "@GLYPHS@"\n' for sz in (22, 24, 25, 26, 28, 32))

def ind_pages(pages):
    return ''.join(u.ind(p, 4) for p in pages)

# ------------------------------------------------------------------ 03 首頁
p03 = (HDR + '''# 03_ui_home — 首頁 (原版圖片畫面: 2x2 功能鍵、燈、停止、24HR、中央上下鍵、ION、Wi-Fi / 濾網圖示) 與 UI 共用資源 (字型、LVGL 基本設定)
# 其他畫面 (設定 / 待機) 在 04_ui_settings.yaml、05_standby.yaml, 以 lvgl.pages 併入。

''' + images(HOME_IMG) + '\n' + FONTS + '''
lvgl:
  buffer_size: 25%
  bg_color: 0x000000
  disp_bg_color: 0x000000
  pages:
''' + ind_pages([u.home()]) + '''
script:
''' + HOME_REFRESH)

# ------------------------------------------------------------------ 04 設定頁
settings_ids = ['refresh_labels', 'step_field', 'toggle_field', 'restore_brightness', 'leave_discard', 'save_and_home', 'goto_ret', 'ask_save', 'ask', 'confirm_ok']
p04 = (HDR + '''# 04_ui_settings — 設定頁: 計時器 3 頁 (含 24HR / 暖房智能、濾網)、螢幕 (亮度 / 休眠 / 待機)、資訊、確認對話框
# 設定改的是「工作副本」, 按「儲存」才生效並存入 flash; 「返回」放棄。

''' + images(SETTINGS_IMG) + '''
globals:
  - id: conf_action
    type: int
    initial_value: '0'
  - id: conf_ret                     # 確認頁取消後要回到的頁面 (0..4)
    type: int
    initial_value: '0'

lvgl:
  pages:
''' + ind_pages([u.frame('set_t1', '計時器', 0, u.timer1(), (0, None, 'set_t2'), ret=0),
                 u.frame('set_t2', '計時器', 0, u.timer2(), (1, 'set_t1', 'set_t3'), ret=1),
                 u.frame('set_t3', '計時器', 0, u.timer3(), (2, 'set_t2', None), ret=2),
                 u.frame('set_scr', '螢幕', 1, u.screen(), ret=3),
                 u.frame('set_info', '資訊', 2, u.infopage(), save=False),
                 u.confirmpages()]) + '''
interval:
  - interval: 1s                     # 資訊頁開著時每秒更新 (IP / 運轉時間)
    then:
      - if:
          condition:
            lvgl.page.is_showing: set_info
          then:
            - script.execute: refresh_labels

script:
''' + ''.join(S[i] for i in settings_ids))

# ------------------------------------------------------------------ 05 待機 / 休眠 / 天氣
p05 = (HDR + '''# 05_standby — 貓咪待機頁 (時間 / 日期 / 天氣)、待機與休眠判斷、天氣下載
# 待機頁: 首頁閒置超過設定秒數就進入 (運轉中也會進入); 休眠: 沒有功能運轉且閒置超過設定秒數才會發生 (運轉中不休眠)。
# 天氣 (Open-Meteo): 只在收到新資訊時才更新, 未收到時維持上一次的資料。座標在主檔 substitutions (weather_lat / weather_lon)。

''' + images(STANDBY_IMG) + '''
lvgl:
  pages:
''' + ind_pages([u.standby()]) + '''
interval:
  - interval: 1s
    then:
      # 休眠: 關背光並暫停 LVGL (觸碰喚醒, 見 01_hardware 的 touchscreen on_release)
      - if:
          condition:
            lambda: 'return !id(sleeping) && hc_should_sleep(lv_disp_get_inactive_time(NULL));'
          then:
            - light.turn_off:
                id: display_backlight
                transition_length: 0s
            - lvgl.pause:
            - lambda: 'id(sleeping) = true;'
      # 待機: 首頁閒置一段時間後顯示貓咪頁
      - if:
          condition:
            and:
              - lvgl.page.is_showing: home
              - lambda: 'return !id(sleeping) && hc_should_standby(lv_disp_get_inactive_time(NULL));'
          then:
            - script.execute: refresh_standby
            - lvgl.page.show: standby
      - if:
          condition:
            lvgl.page.is_showing: standby
          then:
            - script.execute: refresh_standby
  - interval: 30s                    # 天氣: 15 分鐘更新一次, 失敗 30 秒後重試
    then:
      - if:
          condition:
            and:
              - wifi.connected:
              - lambda: 'return hc_wx_due(millis());'
          then:
            - lambda: 'hc_wx_attempt(millis());'
            - http_request.get:
                url: "https://api.open-meteo.com/v1/forecast?latitude=${weather_lat}&longitude=${weather_lon}&current=temperature_2m,relative_humidity_2m,weather_code&timezone=auto"
                capture_response: true
                on_response:
                  then:
                    - lambda: |-
                        if (response->status_code != 200) { ESP_LOGW("weather", "http %d", response->status_code); return; }
                        json::parse_json(body, [](JsonObject root) -> bool {
                          JsonObject cur = root["current"];
                          if (cur.isNull() || !cur["temperature_2m"].is<float>()) return false;
                          hc_wx_set(cur["temperature_2m"].as<float>(), cur["relative_humidity_2m"].as<float>(), cur["weather_code"].as<int>(), millis());
                          return true;
                        });

script:
''' + S['refresh_standby'])

# ------------------------------------------------------------------ 字元清單 (只取會顯示在螢幕上的字串常值)
body = p03 + p04 + p05 + helpers
lits = ''.join(re.findall(r'"([^"\n]*)"', body))
cjk = set(c for c in lits if '\u4e00' <= c <= '\u9fff') | set('°：％、，。')
ascii_ = set(chr(i) for i in range(32, 127)) - set('"\\\'')
glyphs = ''.join(sorted(cjk | ascii_))
for name, txt in (('03_ui_home.yaml', p03), ('04_ui_settings.yaml', p04), ('05_standby.yaml', p05)):
    (ROOT / 'packages' / name).write_text(txt.replace('@GLYPHS@', glyphs), encoding='utf-8')
print('packages/03_ui_home.yaml, 04_ui_settings.yaml, 05_standby.yaml 已產生 (中文字 %d 個)' % len([c for c in glyphs if '\u4e00' <= c <= '\u9fff']))
