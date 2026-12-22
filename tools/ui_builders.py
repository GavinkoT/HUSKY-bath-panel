#!/usr/bin/env python3
"""LVGL 畫面積木庫 (首頁 / 待機 / 設定頁 / 確認頁 的 YAML 產生函式)。由 tools/gen_packages.py 使用, 不單獨執行。"""
import re, pathlib
ROOT = pathlib.Path(__file__).resolve().parent.parent

def ind(t, n):
    return ''.join((' ' * n + l if l.strip() else l) for l in t.splitlines(True))

# ------------------------------------------------------------------ 小積木 (座標都是整個畫面的絕對座標; 內容區從 y=66 開始)
def act(*items):
    return ''.join(f'- {i}\n' if '\n' not in i else '- ' + i.replace('\n', '\n  ') + '\n' for i in items)

def lam(code): return f"lambda: '{code}'"
def run(script, **kw):
    if not kw: return f'script.execute: {script}'
    return f'script.execute:\n  id: {script}\n' + ''.join(f'  {k}: {v}\n' for k, v in kw.items()).rstrip('\n')
def page(p): return f'lvgl.page.show: {p}'

C_CARD, C_CARD_BD, C_STEP, C_STEP_BD, C_LINE, C_DIM = '0x1C1C1E', '0x3A3A3C', '0x2C2C2E', '0x48484A', '0x8E8E93', '0x6C6C70'

def label(id_=None, x=0, y=0, text='', font='font_c28', color='0xFFFFFF', w=None, align=None, extra=''):
    t = '- label:\n'
    if id_: t += f'    id: {id_}\n'
    t += f'    x: {x}\n    y: {y}\n'
    if w: t += f'    width: {w}\n'
    t += f'    text: "{text}"\n    text_font: {font}\n    text_color: {color}\n'
    if align: t += f'    text_align: {align}\n'
    t += '    clickable: false\n' + extra
    return t

def obtn(x, y, w, h, text, font='font_c24', actions='', id_=None, lbl_id=None, radius=12, arrow=False):
    """外框按鈕: 黑底白框白字; 按下時整個框變白底、字變黑 (字色由按鈕繼承, 所以標籤本身不指定顏色)。"""
    t = '- button:\n'
    if id_: t += f'    id: {id_}\n'
    t += (f'    x: {x}\n    y: {y}\n    width: {w}\n    height: {h}\n    radius: {radius}\n    bg_color: 0x000000\n    border_color: 0xFFFFFF\n'
          f'    border_width: 2\n    shadow_width: 0\n    pad_all: 0\n    text_color: 0xFFFFFF\n    text_font: {font}\n'
          '    pressed:\n      bg_color: 0xFFFFFF\n      text_color: 0x000000\n')
    if actions: t += '    on_short_click:\n' + ind(actions, 6)
    t += '    widgets:\n      - label:\n'
    if lbl_id: t += f'          id: {lbl_id}\n'
    t += f'          align: CENTER\n          text: "{text}"\n' + ('          x: 12\n' if arrow else '')
    if arrow:   # 返回鍵的 ← : 內建符號 (繼承按鈕字色, 按下時一起反黑)
        t += '      - label:\n          align: LEFT_MID\n          x: 12\n          text: "\\uF053"\n          text_font: montserrat_20\n'
    return t

def card(x, y, w, h, radius=18):
    return (f'- obj:\n    x: {x}\n    y: {y}\n    width: {w}\n    height: {h}\n    radius: {radius}\n    bg_color: {C_CARD}\n    bg_opa: COVER\n'
            f'    border_color: {C_CARD_BD}\n    border_width: 2\n    pad_all: 0\n    clickable: false\n    scrollable: false\n')

def box(x, y, w, h, bg, bd=None, bw=0, radius=0):
    t = f'- obj:\n    x: {x}\n    y: {y}\n    width: {w}\n    height: {h}\n    radius: {radius}\n    bg_color: {bg}\n    bg_opa: COVER\n'
    if bw: t += f'    border_color: {bd}\n    border_width: {bw}\n'
    else: t += '    border_width: 0\n'
    return t + '    pad_all: 0\n    clickable: false\n    scrollable: false\n'

def line(x, y, w, color=C_CARD_BD): return box(x, y, w, 2, color, radius=1)

def stepper(x0, y, f, name_id=None, unit_id=None):
    """加減鈕組 [◀] 數值 [▶] (組寬 164)。x0, y = 左上角。f = 欄位編號。"""
    act_m = act(run('step_field', idx=f, dir=-1))
    act_p = act(run('step_field', idx=f, dir=1))
    def sb(x, ident, glyph, a_):
        return (f'- button:\n    id: {ident}\n    x: {x}\n    y: {y}\n    width: 40\n    height: 48\n    radius: 10\n    bg_color: {C_STEP}\n'
                f'    border_color: {C_STEP_BD}\n    border_width: 2\n    shadow_width: 0\n    text_color: 0xFFFFFF\n    text_font: montserrat_20\n'
                f'    pressed:\n      bg_color: {C_STEP_BD}\n    on_short_click:\n' + ind(a_, 6) + f'    on_long_press_repeat:\n' + ind(a_, 6) +
                f'    widgets:\n      - label:\n          align: CENTER\n          text: "{glyph}"\n')
    s = sb(x0, f'sm{f}', '\\uF053', act_m)
    s += label(f'lbl_f{f}', x0 + 44, y + 8, '0', 'montserrat_28', w=76, align='CENTER')
    s += sb(x0 + 124, f'sp{f}', '\\uF054', act_p)
    return s

def pill(x, y, t, name, w=76, h=38, text='智能', font='font_c24'):
    """開關鈕: 開 = 白底黑字, 關 = 黑底白字。"""
    return (f'- button:\n    id: tg_{name}\n    x: {x}\n    y: {y}\n    width: {w}\n    height: {h}\n    radius: {h // 2}\n    bg_color: 0x000000\n'
            f'    border_color: 0xFFFFFF\n    border_width: 2\n    shadow_width: 0\n    text_color: 0xFFFFFF\n    text_font: {font}\n'
            f'    on_short_click:\n' + ind(act(run('toggle_field', idx=t)), 6) +
            f'    widgets:\n      - label:\n          id: tgl_{name}\n          align: CENTER\n          text: "{text}"\n')

def idle_pill(x, y, t, name):     # 螢幕頁: ON / OFF 膠囊
    return pill(x, y, t, name, w=74, h=40, text='OFF', font='montserrat_28')

TABS = [('計時器', 'set_t1', 'img_tab_clock', 30, 30, 78), ('螢幕', 'set_scr', 'img_tab_monitor', 34, 28, 52), ('資訊', 'set_info', 'img_tab_info', 30, 30, 52)]
TAB_X, TAB_W = [15, 170, 325], 146            # 移除網路頁後, 三個分頁平均拉寬

def frame(pid, title, tab, body, nav=None, ret=0, save=True):
    w = f'- id: {pid}\n  bg_color: 0x000000\n  on_load:\n    - script.execute: refresh_labels\n  widgets:\n'
    i = obtn(11, 10, 108, 44, '返回', 'font_c24', act(run('leave_discard')), arrow=True)
    i += label(None, 140, 14, title, 'font_c28', w=200, align='CENTER')
    if save: i += obtn(370, 10, 99, 44, '儲存', 'font_c24', act(run('ask_save', ret=ret)))
    i += box(0, 65, 480, 2, C_LINE)
    i += body
    if nav:
        pg, up, down = nav
        i += (f'- button:\n    x: 422\n    y: 77\n    width: 47\n    height: 42\n    radius: 10\n    bg_color: 0x000000\n    border_color: 0xFFFFFF\n    border_width: 2\n'
              f'    shadow_width: 0\n    text_color: {"0xFFFFFF" if up else C_DIM}\n    text_font: montserrat_20\n    pressed:\n      bg_color: {C_STEP}\n'
              + ('    on_short_click:\n' + ind(act(page(up)), 6) if up else '') + '    widgets:\n      - label:\n          align: CENTER\n          text: "\\uF077"\n')
        i += box(437, 127, 18, 234, C_STEP, C_STEP_BD, 2, 9) + box(439, 129 + pg * 80, 14, 70, '0xFFFFFF', radius=7)
        i += (f'- button:\n    x: 422\n    y: 368\n    width: 47\n    height: 42\n    radius: 10\n    bg_color: 0x000000\n    border_color: 0xFFFFFF\n    border_width: 2\n'
              f'    shadow_width: 0\n    text_color: {"0xFFFFFF" if down else C_DIM}\n    text_font: montserrat_20\n    pressed:\n      bg_color: {C_STEP}\n'
              + ('    on_short_click:\n' + ind(act(page(down)), 6) if down else '') + '    widgets:\n      - label:\n          align: CENTER\n          text: "\\uF078"\n')
    i += box(0, 420, 480, 2, C_STEP_BD)
    for k, (nm, tgt, icon, iw, ih, lw) in enumerate(TABS):
        on = (k == tab)
        fg, bg = ('0x000000', '0xFFFFFF') if on else ('0xFFFFFF', '0x000000')
        gx = (TAB_W - 4 - (iw + 6 + lw)) // 2           # 內容區 = 按鈕寬 - 框線 4
        i += (f'- button:\n    x: {TAB_X[k]}\n    y: 428\n    width: {TAB_W}\n    height: 46\n    radius: 23\n    bg_color: {bg}\n    border_color: 0xFFFFFF\n'
              f'    border_width: 2\n    shadow_width: 0\n    pad_all: 0\n    scrollable: false\n    on_short_click:\n' + ind(act(page(tgt)), 6) +
              f'    widgets:\n      - image:\n          src: {icon}\n          align: LEFT_MID\n          x: {gx}\n          clickable: false\n'
              f'          image_recolor: {fg}\n          image_recolor_opa: COVER\n'
              f'      - label:\n          align: LEFT_MID\n          x: {gx + iw + 6}\n          width: {lw}\n          text: "{nm}"\n          text_font: font_c25\n'
              f'          text_color: {fg}\n          text_align: CENTER\n          clickable: false\n')
    return w + ind(i, 4)

# ------------------------------------------------------------------ 設定頁內容 (座標 = 原 ui_settings.c 的座標 + 內容區偏移 y 66)
def timer1():
    b = ''
    for i, (nm, f) in enumerate([('換氣', 0), ('換氣強', 1), ('涼風', 2), ('乾燥', 3)]):
        y = 78 + i * 83
        b += card(11, y, 400, 75) + label(None, 25, y + 20, nm, 'font_c28')
        b += stepper(161, y + 12, f) + label(None, 335, y + 22, '分鐘', 'font_c24')
    return b

def sub_row(y, text, f, unit, name_id=None, unit_id=None):
    b = label(name_id, 107, y + 10, text, 'font_c24', w=72, align='RIGHT')
    b += stepper(187, y, f)
    b += label(unit_id, 357, y + 10, unit, 'font_c24')
    return b

def timer2():
    b = card(11, 74, 400, 164) + label(None, 25, 108, '暖房', 'font_c28') + pill(25, 158, 0, 'heat')
    b += sub_row(88, '沐浴前', 100, '分鐘') + box(107, 155, 292, 2, C_CARD_BD, radius=1) + sub_row(174, '沐浴中', 101, '分鐘')
    b += card(11, 248, 400, 164) + label(None, 25, 282, '24HR', 'font_c28') + pill(25, 332, 1, 'h24')
    b += sub_row(262, '每', 8, '小時', 'nm8', 'un8') + box(107, 329, 292, 2, C_CARD_BD, radius=1) + sub_row(348, '運行', 9, '分鐘', 'nm9', 'un9')
    return b

def timer3():
    b = card(11, 74, 400, 206) + label(None, 25, 86, '濾網設定', 'font_c28')
    b += obtn(275, 82, 124, 40, '濾網重置', 'font_c24', act(run('ask', action=1, ret=2)))
    b += line(25, 132, 372) + label(None, 25, 146, '累計運轉時間', 'font_c28')
    b += label('lbl_filter', 237, 146, '0 小時', 'font_c28', w=160, align='RIGHT')
    b += line(25, 186, 372) + label(None, 25, 208, '計時設定', 'font_c28')
    b += stepper(161, 202, 10) + label(None, 335, 214, '小時', 'font_c24')
    b += obtn(120, 294, 160, 44, '還原預設', 'font_c24', act(run('ask', action=2, ret=2)))
    return b

def screen():
    b = card(11, 74, 458, 75) + label(None, 25, 94, '亮度', 'font_c28')
    b += ('- slider:\n    id: sl_bright\n    x: 161\n    y: 102\n    width: 200\n    height: 18\n    min_value: 10\n    max_value: 100\n    value: 60\n'
          f'    bg_color: {C_STEP}\n    indicator:\n      bg_color: 0x0A84FF\n    knob:\n      bg_color: 0xFFFFFF\n      pad_all: 6\n    on_value:\n'
          '      - lambda: |-\n          hc_set(F_BRIGHT, (int)x);\n          hc_screen_sanitize_p(&g_wsc);\n          char b[8];\n'
          '          snprintf(b, sizeof b, "%d%%", (int)g_wsc.brightness);\n          lv_label_set_text(id(lbl_f13), b);\n'
          '      - light.turn_on:\n          id: display_backlight\n          brightness: !lambda \'return g_wsc.brightness / 100.0f;\'\n          transition_length: 0s\n')
    b += label('lbl_f13', 379, 94, '60%', 'montserrat_28', w=80, align='RIGHT')
    for y, title, tg, f, unit, n in [(158, '休眠設定', 3, 12, '秒 進入休眠', 'sleep'), (288, '待機', 2, 11, '秒 進入待機', 'stby')]:
        b += card(11, y, 458, 122) + label(None, 25, y + 12, title, 'font_c28') + idle_pill(383, y + 10, tg, n)
        b += line(25, y + 58, 430) + label(f'nm{f}', 51, y + 76, '閒置', 'font_c24')
        b += stepper(111, y + 66, f) + label(f'un{f}', 283, y + 76, unit, 'font_c24')
    return b

def infopage():
    b = ''
    for i in range(5):
        y = 74 + i * 60
        b += card(11, y, 458, 52, 16) + label(f'lbl_info{i}', 25, y + 9, '', 'font_c28', w=430, extra='    long_mode: DOT\n')
    b += obtn(150, 374, 180, 42, '重新啟動', 'font_c24', act(run('ask', action=3, ret=4)))
    return b

def dialog(pid, title_id, sub_id, buttons, title='', sub=''):
    """確認對話框 (原版是浮在設定頁上的遮罩, 這裡用獨立頁面做出同樣外觀)。buttons: [(x, w, text, actions, lbl_id)]"""
    w = f'- id: {pid}\n  bg_color: 0x000000\n  widgets:\n'
    i = ('- obj:\n    x: 52\n    y: 145\n    width: 376\n    height: 190\n    radius: 14\n    bg_color: 0x111111\n    bg_opa: COVER\n'
         '    border_color: 0x8A8A8A\n    border_width: 2\n    pad_all: 0\n    clickable: false\n    scrollable: false\n')
    i += label(title_id, 64, 165, title, 'font_c28', w=348, align='CENTER')
    i += label(sub_id, 64, 207, sub, 'font_c24', color='0xC8C8C8', w=348, align='CENTER')
    for x, bw, text, actions, lid in buttons:
        i += obtn(x, 261, bw, 48, text, 'font_c24', actions, lbl_id=lid)
    return w + ind(i, 4)

def confirmpages():
    c2 = dialog('confirm2', 'lbl_c2_title', 'lbl_c2_sub',
                [(98, 132, '確認', act(run('confirm_ok')), 'lbl_c2_ok'), (250, 132, '取消', act(run('goto_ret')), None)])
    c3 = dialog('confirm3', 'lbl_c3_title', 'lbl_c3_sub',
                [(66, 128, '儲存並返回', act(run('save_and_home')), None), (202, 104, '不儲存', act(run('leave_discard')), None),
                 (314, 100, '取消', act(run('goto_ret')), None)], title='是否要儲存變更', sub='設定尚未儲存')
    return c2 + c3

# ------------------------------------------------------------------ 首頁 / 待機頁
def img(id_, src, x, y, hidden=True, recolor=None, extra=''):
    t = f'- image:\n    id: {id_}\n    src: {src}\n    x: {x}\n    y: {y}\n    clickable: false\n'
    if hidden: t += '    hidden: true\n'
    if recolor: t += f'    image_recolor: {recolor}\n    image_recolor_opa: COVER\n'
    return t + extra

def zone(id_, x, y, w, h, actions, extra=''):
    return (f'- button:\n    id: {id_}\n    x: {x}\n    y: {y}\n    width: {w}\n    height: {h}\n    bg_opa: TRANSP\n    border_width: 0\n'
            f'    shadow_width: 0\n    outline_width: 0\n' + extra + ('    on_short_click:\n' + ind(actions, 6) if actions else ''))

def tap(call): return act(lam(call), run('refresh'))

def home():
    b = '- image:\n    src: img_bg\n    x: 0\n    y: 0\n    clickable: false\n'
    for n, xy in [('vent', (0, 50)), ('vent2', (0, 50)), ('heat', (244, 50)), ('heat_pre', (244, 50)), ('heat_in', (244, 50)),
                  ('cool', (0, 229)), ('dry', (244, 229)), ('light', (0, 381)), ('stop', (244, 388)), ('ion', (83, 0))]:
        b += img(f'w_{n}_on', f'img_{n}_on', *xy)
    b += img('w_wifi', 'img_wifi_mask', 394, 2, hidden=False, recolor='0xEEF2F6')
    b += img('w_filter', 'img_filter_mask', 342, 1, recolor='0xFFB020')
    b += img('w_txt_stop', 'img_txt_stop', 322, 404, hidden=False, recolor='0xFF3429')
    b += img('w_txt_cool', 'img_txt_cool', 299, 404, recolor='0xFFFFFF')
    b += img('w_txt_standby', 'img_txt_standby', 298, 405, recolor='0xFF3429')
    b += img('w_up', 'img_up_on', 156, 146) + img('w_down', 'img_down_on', 156, 232)
    b += ('- obj:\n    id: w_24_fill\n    x: 4\n    y: 4\n    width: 74\n    height: 34\n    radius: 7\n    bg_color: 0x00C96B\n    bg_opa: COVER\n'
          '    border_color: 0x00FF83\n    border_width: 2\n    pad_all: 0\n    clickable: false\n    scrollable: false\n    hidden: true\n'
          '    widgets:\n      - label:\n          align: CENTER\n          text: "24HR"\n          text_font: montserrat_20\n          text_color: 0xFFFFFF\n')
    b += ('- label:\n    id: lbl_time\n    x: 145\n    y: -4\n    width: 190\n    text: ""\n    text_align: CENTER\n    text_font: montserrat_40\n'
          '    text_letter_space: -2\n    text_color: 0xFFFFFF\n    clickable: false\n')
    b += zone('z_24', 0, 0, 86, 49, tap('hc_panel_mode(HEATER_MODE_24HR);'))
    b += zone('z_gear', 440, 0, 40, 49, act(lam('hc_work_begin();'), page('set_t1')))
    b += zone('z_vent', 0, 50, 236, 170, tap('hc_panel_mode(HEATER_MODE_VENT);'))
    b += zone('z_heat', 244, 50, 236, 170, tap('hc_panel_mode(HEATER_MODE_HEAT);'))
    b += zone('z_cool', 0, 229, 236, 152, tap('hc_panel_mode(HEATER_MODE_COOL);'))
    b += zone('z_dry', 244, 229, 236, 152, tap('hc_panel_mode(HEATER_MODE_DRY);'))
    b += zone('z_light', 0, 388, 236, 92, tap('hc_panel_light();'))
    b += zone('z_stop', 244, 388, 236, 92, tap('hc_panel_stop();'))
    b += ('- button:\n    id: z_dead\n    x: 142\n    y: 128\n    width: 196\n    height: 196\n    radius: 98\n    bg_opa: TRANSP\n'
          '    border_width: 0\n    shadow_width: 0\n    outline_width: 0\n')
    for nm, y, h, step in [('up', 146, 80, '+1'), ('down', 232, 80, '-1')]:
        b += zone('z_' + nm, 156, y, 169, h, tap(f'hc_panel_adjust({step});'),
                  extra=(f'    on_press:\n      - if:\n          condition:\n            lambda: \'return !heater_logic_cooling(&g_hs);\'\n          then:\n            - lvgl.widget.show: w_{nm}\n'
                 f'    on_release:\n      - lvgl.widget.hide: w_{nm}\n'))
    return '- id: home\n  widgets:\n' + ind(b, 4)

def standby():
    b = '- image:\n    src: img_sb_bg\n    x: 0\n    y: 0\n    clickable: false\n'
    b += label('sb_time', 24, 8, '--:--', 'montserrat_48')
    b += img('w_wx', 'img_wx_cloud', 344, 14, extra='    scale: 1.2\n')
    b += label('sb_wx_text', 298, 102, '--', 'font_c32', w=172, align='CENTER')
    b += label('sb_date', 28, 70, '', 'font_c26', '0xD5DEEA')
    b += img('w_thermo', 'img_sb_thermo', 30, 120, hidden=False, recolor='0xBFE3FF')
    b += label('sb_temp', 58, 110, '--.-°C', 'font_c32')
    b += img('w_drop', 'img_sb_drop', 186, 122, hidden=False, recolor='0xBFE3FF')
    b += label('sb_hum', 216, 110, '--%', 'font_c32')
    b += ('- obj:\n    id: sb_note\n    x: 130\n    y: 436\n    width: 220\n    height: 36\n    radius: 18\n    bg_color: 0x000000\n    bg_opa: 50%\n'
          '    border_width: 0\n    pad_all: 0\n    clickable: false\n    scrollable: false\n    widgets:\n      - label:\n          align: CENTER\n'
          '          text: "Wi-Fi 未連線"\n          text_font: font_c24\n          text_color: 0xD5DEEA\n')
    b += zone('z_sb', 0, 0, 480, 480, act(page('home')))
    return '- id: standby\n  widgets:\n' + ind(b, 4)

# ------------------------------------------------------------------ 腳本
STEP_FIELDS = [0, 1, 2, 3, 8, 9, 10, 11, 12, 100, 101]
def refresh_labels():
    c = ['char b[48];']
    for f in STEP_FIELDS:
        c.append(f'snprintf(b, sizeof b, "%d", hc_get({f})); lv_label_set_text(id(lbl_f{f}), b);')
    c.append('snprintf(b, sizeof b, "%d%%", hc_get(F_BRIGHT)); lv_label_set_text(id(lbl_f13), b);')
    c.append('lv_slider_set_value(id(sl_bright), hc_get(F_BRIGHT), LV_ANIM_OFF);')
    c.append('auto pill = [](lv_obj_t *btn, lv_obj_t *l, bool on, bool ab) {')
    c.append('  lv_obj_set_style_bg_color(btn, lv_color_hex(on ? 0x30D158 : (ab ? 0x2C2C2E : 0x000000)), 0);')
    c.append('  lv_obj_set_style_text_color(btn, lv_color_hex(on ? 0x000000 : 0xFFFFFF), 0);')
    c.append('  if (ab) lv_label_set_text(l, on ? "ON" : "OFF"); };')
    for t, n, ab in [(0, 'heat', 0), (1, 'h24', 0), (2, 'stby', 1), (3, 'sleep', 1)]:
        c.append(f'pill(id(tg_{n}), id(tgl_{n}), hc_toggle_get({t}), {"true" if ab else "false"});')
    # 智能 / 開關關閉時, 該列加減鈕、數值、名稱、單位變灰且不可按 (同原版)
    c.append('auto enable = [](lv_obj_t *m, lv_obj_t *p, lv_obj_t *v, lv_obj_t *n, lv_obj_t *u, bool on) {')
    c.append('  const lv_color_t col = lv_color_hex(on ? 0xFFFFFF : 0x6C6C70);')
    c.append('  lv_obj_t *bs[2] = {m, p};')
    c.append('  for (lv_obj_t *x : bs) { if (on) lv_obj_add_flag(x, LV_OBJ_FLAG_CLICKABLE); else lv_obj_clear_flag(x, LV_OBJ_FLAG_CLICKABLE); lv_obj_set_style_text_color(x, col, 0); }')
    c.append('  lv_obj_t *ls[3] = {v, n, u};')
    c.append('  for (lv_obj_t *x : ls) lv_obj_set_style_text_color(x, col, 0); };')
    c.append('enable(id(sm8), id(sp8), id(lbl_f8), id(nm8), id(un8), g_whc.h24_smart);')
    c.append('enable(id(sm9), id(sp9), id(lbl_f9), id(nm9), id(un9), g_whc.h24_smart);')
    c.append('enable(id(sm11), id(sp11), id(lbl_f11), id(nm11), id(un11), g_wsc.standby_on);')
    c.append('enable(id(sm12), id(sp12), id(lbl_f12), id(nm12), id(un12), g_wsc.sleep_on);')
    c.append('snprintf(b, sizeof b, "%u 小時", (unsigned)(g_run_filter / 3600u)); lv_label_set_text(id(lbl_filter), b);')
    c.append('auto *w = wifi::global_wifi_component;')
    c.append('const bool wc = w->is_connected();')
    c.append('char ssid_buf[33] = "未連線";')
    c.append('if (wc) { w->wifi_ssid_to(ssid_buf); }')
    c.append('char ip_buf[40] = "--";')
    c.append('if (wc) { network::get_ip_addresses()[0].str_to(ip_buf); }')
    c.append('std::string l0 = std::string("連線網路：") + ssid_buf; std::string l1 = std::string("IP：") + ip_buf;')
    c.append('lv_label_set_text(id(lbl_info0), l0.c_str()); lv_label_set_text(id(lbl_info1), l1.c_str());')
    c.append('std::string l2 = "MAC：" + get_mac_address_pretty(); lv_label_set_text(id(lbl_info2), l2.c_str());')
    c.append('std::string l3 = "總運轉時間：" + hc_runtime_text(g_run_total); lv_label_set_text(id(lbl_info3), l3.c_str());')
    c.append('std::string l4 = "韌體版本：V${version}"; lv_label_set_text(id(lbl_info4), l4.c_str());')
    return '  - id: refresh_labels\n    then:\n      - lambda: |-\n' + ind('\n'.join(c) + '\n', 10)

BRIGHT_LIVE = """light.turn_on:
                id: display_backlight
                brightness: !lambda 'return g_sc.brightness / 100.0f;'
                transition_length: 0s"""

def scripts():
    s = 'script:\n'
    s += refresh_labels()
    s += """  - id: step_field
    parameters:
      idx: int
      dir: int
    then:
      - lambda: 'hc_step(idx, dir);'
      - script.execute: refresh_labels
  - id: toggle_field
    parameters:
      idx: int
    then:
      - lambda: 'hc_toggle(idx);'
      - script.execute: refresh_labels
  - id: restore_brightness           # 放棄未儲存的亮度預覽
    then:
      - light.turn_on:
          id: display_backlight
          brightness: !lambda 'return g_sc.brightness / 100.0f;'
          transition_length: 0s
  - id: leave_discard                # 返回 / 不儲存: 放棄工作副本, 回首頁
    then:
      - script.execute: restore_brightness
      - lvgl.page.show: home
  - id: save_and_home                # 儲存並返回: 工作副本寫回並存入 flash
    then:
      - lambda: |-
          hc_work_commit();
          hc_store_save(id(cfg_store).data());
      - script.execute: restore_brightness
      - lvgl.page.show: home
  - id: goto_ret                     # 取消確認: 回到開啟確認前的頁面 (0..4 = 計時器 1~3 / 螢幕 / 資訊)
    then:
"""
    for n, pg in enumerate(['set_t1', 'set_t2', 'set_t3', 'set_scr', 'set_info']):
        s += f"      - if:\n          condition:\n            lambda: 'return id(conf_ret) == {n};'\n          then:\n            - lvgl.page.show: {pg}\n"
    s += """  - id: ask_save
    parameters:
      ret: int
    then:
      - lambda: 'id(conf_ret) = ret;'
      - lvgl.page.show: confirm3
  - id: ask
    parameters:
      action: int
      ret: int
    then:
      - lambda: |-
          id(conf_action) = action;
          id(conf_ret) = ret;
          lv_label_set_text(id(lbl_c2_title), action == 1 ? "是否要重置" : (action == 2 ? "是否要還原預設" : "是否要重新啟動"));
          lv_label_set_text(id(lbl_c2_sub), action == 1 ? "濾網累計運轉時數" : (action == 2 ? "計時器設定將恢復預設值" : "重新啟動後生效"));
          lv_label_set_text(id(lbl_c2_ok), action == 1 ? "重置" : (action == 2 ? "還原" : "確認"));
      - lvgl.page.show: confirm2
  - id: confirm_ok
    then:
      - lambda: |-
          if (id(conf_action) == 1) {
            g_run_filter = 0; id(run_store)[0] = g_run_total; id(run_store)[1] = 0;
          } else if (id(conf_action) == 2) {
            hc_work_defaults();
          } else if (id(conf_action) == 3) {
            App.safe_reboot();
          }
      - script.execute: goto_ret
  - id: refresh_standby
    then:
      - lambda: |-
          auto now = id(sntp_time).now();
          const bool synced = now.is_valid();
          lv_label_set_text(id(sb_time), hc_clock_text(synced, now.hour, now.minute).c_str());
          lv_label_set_text(id(sb_date), hc_date_text(synced, now.year, now.month, now.day_of_month, (int)now.day_of_week - 1).c_str());
          float t, h; int code;
          char b[24];
          if (hc_wx_get(millis(), &t, &h, &code)) {
            snprintf(b, sizeof b, "%.1f°C", (double)t); lv_label_set_text(id(sb_temp), b);
            snprintf(b, sizeof b, "%d%%", (int)(h + 0.5f)); lv_label_set_text(id(sb_hum), b);
            lv_label_set_text(id(sb_wx_text), hc_weather_text(code));
            const lv_image_dsc_t *icons[7] = { id(img_wx_sun)->get_lv_image_dsc(), id(img_wx_partly)->get_lv_image_dsc(), id(img_wx_rain)->get_lv_image_dsc(),
                                   id(img_wx_wind)->get_lv_image_dsc(), id(img_wx_thunder)->get_lv_image_dsc(), id(img_wx_night)->get_lv_image_dsc(),
                                   id(img_wx_cloud)->get_lv_image_dsc() };
            lv_img_set_src(id(w_wx), icons[hc_weather_icon(code, now.hour)]);
            lv_obj_clear_flag(id(w_wx), LV_OBJ_FLAG_HIDDEN);
          } else {
            lv_label_set_text(id(sb_temp), "--.-°C"); lv_label_set_text(id(sb_hum), "--%"); lv_label_set_text(id(sb_wx_text), "--");
            lv_obj_add_flag(id(w_wx), LV_OBJ_FLAG_HIDDEN);
          }
          if (wifi::global_wifi_component->is_connected()) lv_obj_add_flag(id(sb_note), LV_OBJ_FLAG_HIDDEN);
          else lv_obj_clear_flag(id(sb_note), LV_OBJ_FLAG_HIDDEN);
"""
    s += REFRESH
    return s

REFRESH = '''  - id: refresh
    mode: restart
    then:
      - lambda: |-
          // ---- 1. 匯流排輸出: 面板狀態 -> 主機畫面 (SPI); bus_output = "false" 時完全不送 ----
          hc_bus_update();
          const bool wait24 = hc_wait24(&g_hs);
          if (!heater_logic_cooling(&g_hs) && !wait24) id(blink_on) = true;
          const std::string bus = gh566_out::out_text() + " (" + gh566_out::out_hex_text() + ")";
          if (!id(t_bus).has_state() || id(t_bus).state != bus) id(t_bus).publish_state(bus);

          // ---- 2. 首頁: 與原版相同, 用圖片顯示 / 隱藏 (只在內容改變時更新) ----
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

          // ---- 3. Home Assistant 狀態 (只在改變時回報) ----
          auto pub_sw = [](switch_::Switch *s, bool v) { if (s->state != v) s->publish_state(v); };
          pub_sw(id(sw_light), g_hs.light);
          const std::string sel = hc_select_text(&g_hs);
          if (!id(sel_mode).has_state() || id(sel_mode).current_option() != sel) id(sel_mode).publish_state(sel);
          const std::string st = hc_status_text(&g_hs);
          if (!id(t_status).has_state() || id(t_status).state != st) id(t_status).publish_state(st);
          const float remain_min = active ? (float)((g_hs.remain_s + 59) / 60) : 0.0f;
          if (!id(s_remain_min).has_state() || id(s_remain_min).state != remain_min) id(s_remain_min).publish_state(remain_min);
          const bool running = heater_logic_running(&g_hs);
          if (!id(b_running).has_state() || id(b_running).state != running) id(b_running).publish_state(running);
          if (!id(b_cooling).has_state() || id(b_cooling).state != cooling) id(b_cooling).publish_state(cooling);
          if (!id(b_filter_due).has_state() || id(b_filter_due).state != fdue) id(b_filter_due).publish_state(fdue);
          const float fh = (float)(g_run_filter / 3600u), th = (float)(g_run_total / 3600u);
          if (!id(s_filter_h).has_state() || id(s_filter_h).state != fh) id(s_filter_h).publish_state(fh);
          if (!id(s_total_h).has_state() || id(s_total_h).state != th) id(s_total_h).publish_state(th);
'''

INTERVALS = '''interval:
  - interval: 1s
    then:
      - lambda: |-
          heater_logic_tick(&g_hs, &g_hc, 1);
          if (hc_runtime_tick(heater_logic_running(&g_hs))) {
            id(run_store)[0] = g_run_total;
            id(run_store)[1] = g_run_filter;
          }
      - script.execute: refresh
      # 休眠: 關背光並暫停 LVGL (觸碰喚醒, 見 touchscreen on_release)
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
      - if:
          condition:
            lvgl.page.is_showing: set_info
          then:
            - script.execute: refresh_labels
  - interval: 500ms
    then:
      - lambda: 'id(blink_on) = !id(blink_on);'
      - if:
          condition:
            lambda: 'return heater_logic_cooling(&g_hs) || hc_wait24(&g_hs);'
          then:
            - script.execute: refresh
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
'''

IMAGES = [('img_bg', 'panel_background', 'opaque')] + [(n, n, 'opaque') for n in
    ['img_vent_on', 'img_vent2_on', 'img_heat_on', 'img_heat_pre_on', 'img_heat_in_on', 'img_cool_on', 'img_dry_on', 'img_light_on', 'img_stop_on', 'img_ion_on']] + \
    [(n, n, 'alpha_channel') for n in ['img_up_on', 'img_down_on', 'img_wifi_mask', 'img_filter_mask', 'img_txt_stop', 'img_txt_cool', 'img_txt_standby']] + \
    [('img_sb_bg', 'standby_bg', 'opaque')] + [(n, n, 'alpha_channel') for n in ['img_sb_drop', 'img_sb_thermo']] + \
    [(n, n, 'alpha_channel') for n in ['img_tab_clock', 'img_tab_monitor', 'img_tab_info']] + [(f'img_wx_{n}', f'img_wx_{n}', 'alpha_channel') for n in ['sun', 'partly', 'rain', 'wind', 'thunder', 'night', 'cloud']]
