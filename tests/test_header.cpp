#define GH566_OUT_HOST_TEST
#include <cassert>
#include <cstdio>
#include <cstring>
#include "../logic/heater_logic_esphome.h"
#define CK(c) do { if(!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); return 1; } } while(0)
int main()
{
    hc_boot();
    CK(g_hs.mode == HEATER_MODE_NONE && g_hc.vent_min == 30);
    CK(hc_remote_mode(HEATER_MODE_VENT, false) && g_hs.mode == HEATER_MODE_VENT);
    CK(!hc_remote_mode(HEATER_MODE_VENT, false));                       /* 重複 ON 不循環 */
    CK(hc_remote_sub(HEATER_MODE_VENT, HEATER_SUB_VENT_STRONG, false) && g_hs.sub == HEATER_SUB_VENT_STRONG);
    CK(!hc_remote_sub(HEATER_MODE_VENT, HEATER_SUB_VENT_STRONG, false));
    CK(!hc_remote_mode(HEATER_MODE_DRY, false) && g_hs.mode == HEATER_MODE_VENT);   /* 加熱未允許 */
    CK(hc_remote_mode(HEATER_MODE_DRY, true) && g_hs.mode == HEATER_MODE_DRY);
    CK(heater_logic_tick(&g_hs, &g_hc, 10) == false);
    CK(hc_panel_stop() && g_hs.remain_s == 30 && heater_logic_cooling(&g_hs));      /* 滿 10 秒: 強制冷卻 */
    CK(std::string(hc_status_text(&g_hs)) == "冷卻中" && hc_time_text(&g_hs, true) == "30" && hc_time_text(&g_hs, false) == "");
    CK(!hc_panel_stop());
    CK(!hc_panel_adjust(+1) && !hc_panel_adjust(-1) && g_hs.remain_s == 30);          /* 冷卻中時間 +/- 凍結 */
    heater_logic_tick(&g_hs, &g_hc, 30);
    CK(g_hs.mode == HEATER_MODE_NONE);
    CK(hc_remote_light(true) && g_hs.light && !hc_remote_light(true));
    CK(!hc_panel_stop() && g_hs.light);                                              /* 停止不關燈 */
    CK(hc_remote_sub(HEATER_MODE_HEAT, HEATER_SUB_HEAT_IN, true) && g_hs.sub == HEATER_SUB_HEAT_IN && std::string(hc_status_text(&g_hs)) == "沐浴中");
    CK(hc_time_text(&g_hs, true) == "30:00");
    CK(hc_remote_mode(HEATER_MODE_COOL, false) && heater_logic_cooling(&g_hs) && !hc_panel_adjust(+1));     /* 暖房 -> 涼風: 先冷卻 30 秒 (時間 +/- 鎖住) */
    heater_logic_tick(&g_hs, &g_hc, 30);
    CK(!heater_logic_cooling(&g_hs) && hc_panel_adjust(+1) && hc_time_text(&g_hs, true) == "3:09:30");
    /* ---- 階段 2 輔助 (設定頁: 工作副本, 按儲存才生效) ---- */
    hc_boot(); hc_defaults_all(); hc_work_begin();
    hc_step(F_VENT, +1);            CK(g_whc.vent_min == 35 && g_hc.vent_min == 30);        /* 只改副本 */
    hc_step(F_VENT, -1); hc_step(F_VENT, -1); CK(g_whc.vent_min == 25);
    for (int i = 0; i < 200; i++) hc_step(F_VENT, -1);
    CK(g_whc.vent_min == 5);                                  /* 下限 */
    for (int i = 0; i < 500; i++) hc_step(F_VENT, +1);
    CK(g_whc.vent_min == HEATER_MAX_MIN_VENT);                /* 上限 */
    CK(g_hc.vent_min == 30);                                  /* 還沒儲存: 正式設定不變 */
    hc_step(F_H24_EVERY, +1);       CK(g_whc.h24_every_h == hc_get(F_H24_EVERY));
    hc_toggle(T_HEAT_SMART);        CK(g_whc.heat_smart && hc_resolve(F_PRE_CUR) == F_PRE1 && hc_resolve(F_IN_CUR) == F_IN1 && !g_hc.heat_smart);
    int b0 = hc_get(F_PRE_CUR); hc_step(F_PRE_CUR, +1); CK(g_whc.heat_pre_min[1] == b0 + 5 || g_whc.heat_pre_min[1] + g_whc.heat_in_min[1] <= 180);
    hc_toggle(T_HEAT_SMART);
    for (int i = 0; i < 100; i++) hc_step(F_BRIGHT, +1);
    CK(g_wsc.brightness == 100 && g_sc.brightness == 60);
    for (int i = 0; i < 100; i++) hc_step(F_BRIGHT, -1);
    CK(g_wsc.brightness == 10);
    hc_toggle(T_SLEEP_ON); CK(!g_wsc.sleep_on && g_sc.sleep_on); hc_toggle(T_SLEEP_ON); CK(g_wsc.sleep_on);
    /* 儲存 (commit) / 放棄 (重新 begin) */
    hc_work_commit();               CK(g_hc.vent_min == HEATER_MAX_MIN_VENT && g_sc.brightness == 10);
    hc_defaults_all(); hc_work_begin(); hc_step(F_DRY, -1); hc_work_begin();   /* 放棄: 重新複製正式設定 */
    CK(g_whc.dry_min == g_hc.dry_min);
    hc_step(F_DRY, +1); hc_work_defaults(); CK(g_whc.dry_min == g_hc.dry_min);  /* 還原預設只動計時器副本 */
    /* 儲存 / 還原 */
    hc_defaults_all(); g_hc.dry_min = 95; g_hc.heat_smart = true; g_hc.filter_limit_h = 500; g_sc.brightness = 35; g_sc.standby_on = false; g_sc.sleep_s = 300;
    int st[HC_STORE_N] = {0}; hc_store_save(st);
    hc_defaults_all();
    CK(hc_store_load(st) && g_hc.dry_min == 95 && g_hc.heat_smart && g_hc.filter_limit_h == 500 && g_sc.brightness == 35 && !g_sc.standby_on && g_sc.sleep_s == 300);
    int zero[HC_STORE_N] = {0};
    CK(!hc_store_load(zero) && g_hc.vent_min == 30 && g_sc.brightness == 60);   /* 第一次開機 -> 預設值 */
    /* 運轉時間: 每 600 秒或運轉剛停止才存 */
    g_run_total = g_run_filter = g_run_unsaved = 0; g_run_was = false;
    int saves = 0; for (int i = 0; i < 1300; i++) if (hc_runtime_tick(true)) saves++;
    CK(saves == 2 && g_run_total == 1300 && g_run_filter == 1300);
    CK(hc_runtime_tick(false) && !hc_runtime_tick(false));
    g_hc.filter_limit_h = 10; g_run_filter = 36000 - 1; CK(!hc_filter_due()); g_run_filter = 36000; CK(hc_filter_due());
    CK(hc_runtime_text(90000) == "1 天 1 小時" && hc_runtime_text(5400) == "1 小時 30 分");
    /* 休眠 / 待機 */
    hc_boot(); hc_defaults_all();
    CK(!hc_should_sleep(119000) && hc_should_sleep(120000) && !hc_should_standby(59000) && hc_should_standby(60000));
    hc_panel_mode(HEATER_MODE_VENT); CK(!hc_should_sleep(999999) && hc_should_standby(999999) && !hc_should_standby(1000));       /* 運轉中: 可進入待機頁面, 但不休眠 */
    hc_panel_stop(); g_sc.sleep_on = false; g_sc.standby_on = false; CK(!hc_should_sleep(999999) && !hc_should_standby(999999));
    /* 天氣 */
    CK(hc_wx_due(0)); hc_wx_attempt(1000); CK(!hc_wx_due(20000) && hc_wx_due(31000));                       /* 失敗: 30 秒重試 */
    hc_wx_set(23.4f, 71.f, 61, 5000); CK(!hc_wx_due(5000 + 14 * 60000) && hc_wx_due(1000 + 15 * 60000 + 1));
    float t, h; int code; CK(hc_wx_get(6000, &t, &h, &code) && code == 61 && std::string(hc_weather_text(code)) == "小雨");
    CK(hc_wx_get(5000 + 100u * 3600u * 1000u, &t, &h, &code) && code == 61 && t > 23.3f && t < 23.5f);      /* 不會過期: 維持上一次資訊 */
    hc_wx_attempt(1000 + 15 * 60000 + 1);                                                                   /* 這次更新失敗 (沒有呼叫 hc_wx_set) */
    CK(hc_wx_get(2000000, &t, &h, &code) && code == 61 && t > 23.3f && t < 23.5f);                           /* 仍維持上一次 */
    CK(!hc_wx_due(1000 + 15 * 60000 + 1 + 29000) && hc_wx_due(1000 + 15 * 60000 + 1 + 30000));              /* 失敗後 30 秒重試 */
    hc_wx_set(20.f, 80.f, 0, 3000000);  CK(hc_wx_get(0, &t, &h, &code) && code == 0 && t > 19.9f && t < 20.1f);   /* 收到新資訊才更新 */
    CK(hc_weather_icon(0, 12) == 0 && hc_weather_icon(0, 22) == 5 && hc_weather_icon(2, 10) == 1 && hc_weather_icon(95, 10) == 4 && hc_weather_icon(45, 10) == 3 && hc_weather_icon(999, 3) == 6);
    CK(hc_clock_text(true, 7, 5) == "07:05" && hc_clock_text(false, 7, 5) == "--:--");
    CK(hc_date_text(true, 2026, 12, 1, 2) == "2026年12月01日 週二" && hc_date_text(false, 0, 0, 0, 0) == "----");
    CK(hc_wifi_level(false, -40) == 0 && hc_wifi_level(true, -50) == 4 && hc_wifi_level(true, -80) == 1);
    /* ---- HA 下拉選單 / 智能暖房階段 ---- */
    hc_boot(); hc_defaults_all();
    CK(std::string(hc_select_text(&g_hs)) == "停止");
    CK(hc_remote_select("換氣", false) && std::string(hc_select_text(&g_hs)) == "換氣");
    CK(!hc_remote_select("換氣", false));
    CK(hc_remote_select("換氣強", false) && std::string(hc_select_text(&g_hs)) == "換氣強");
    CK(!hc_remote_select("沐浴前", false) && std::string(hc_select_text(&g_hs)) == "換氣強");                  /* 未允許遠端加熱 */
    CK(hc_remote_select("沐浴前", true) && std::string(hc_select_text(&g_hs)) == "沐浴前");
    CK(hc_remote_select("沐浴中", true) && std::string(hc_select_text(&g_hs)) == "沐浴中");
    CK(hc_remote_select("沐浴前", true) && std::string(hc_select_text(&g_hs)) == "沐浴前");
    CK(hc_remote_select("涼風", false) && std::string(hc_select_text(&g_hs)) == "涼風" && heater_logic_cooling(&g_hs));   /* 沐浴前 -> 涼風: 先冷卻 30 秒 */
    heater_logic_tick(&g_hs, &g_hc, 30);
    CK(hc_remote_select("乾燥", true) && std::string(hc_select_text(&g_hs)) == "乾燥" && !heater_logic_cooling(&g_hs));   /* 涼風 -> 乾燥: 不冷卻 */
    heater_logic_tick(&g_hs, &g_hc, 12);
    CK(hc_remote_select("停止", true) && heater_logic_cooling(&g_hs) && std::string(hc_select_text(&g_hs)) == "乾燥");   /* 運轉滿 10 秒: 先冷卻, 選單仍顯示乾燥 */
    heater_logic_tick(&g_hs, &g_hc, 30);
    CK(std::string(hc_select_text(&g_hs)) == "停止");
    CK(hc_remote_select("24HR", false) && std::string(hc_select_text(&g_hs)) == "24HR");
    hc_panel_stop();
    g_hc.heat_smart = true; g_hc.heat_pre_min[1] = 15; g_hc.heat_in_min[1] = 25;
    CK(hc_remote_select("沐浴中", true) && std::string(hc_select_text(&g_hs)) == "沐浴前" && std::string(hc_status_text(&g_hs)) == "沐浴前");   /* 智能: 永遠先沐浴前 */
    heater_logic_tick(&g_hs, &g_hc, 15 * 60);
    CK(std::string(hc_select_text(&g_hs)) == "沐浴中" && std::string(hc_status_text(&g_hs)) == "沐浴中");
    CK(!hc_remote_select("沐浴前", true) && std::string(hc_select_text(&g_hs)) == "沐浴中");                  /* 智能: 不能手動切換階段 */
    hc_panel_stop(); heater_logic_tick(&g_hs, &g_hc, 30);                                                     /* 先冷卻 30 秒後自動停止 */
    CK(g_hs.mode == HEATER_MODE_NONE && !heater_logic_standby_label(&g_hs));
    heater_logic_tick(&g_hs, &g_hc, 5); CK(heater_logic_standby_label(&g_hs));                              /* 停止滿 5 秒: 待機中 */
    /* 冷卻中變換模式 (面板與 HA 選單): 新模式立刻開始並重新計時, 冷卻鎖照舊走完, 結束後停止鍵立刻有效 */
    hc_boot(); hc_defaults_all();
    hc_panel_mode(HEATER_MODE_DRY); heater_logic_tick(&g_hs, &g_hc, 600); hc_panel_stop();
    CK(heater_logic_cooling(&g_hs) && !hc_panel_stop());
    heater_logic_tick(&g_hs, &g_hc, 10);                                                                       /* 冷卻剩 20 秒 */
    CK(hc_remote_select("沐浴前", true) && g_hs.mode == HEATER_MODE_HEAT && std::string(hc_select_text(&g_hs)) == "沐浴前");
    CK(heater_logic_cooling(&g_hs) && hc_time_text(&g_hs, true) == "20" && hc_time_text(&g_hs, false) == "" && std::string(hc_status_text(&g_hs)) == "冷卻中");
    CK(!hc_remote_select("停止", true) && g_hs.mode == HEATER_MODE_HEAT && !hc_panel_adjust(+1));              /* 冷卻鎖: 停止與時間 +/- 無效 */
    heater_logic_tick(&g_hs, &g_hc, 20);
    CK(!heater_logic_cooling(&g_hs) && hc_time_text(&g_hs, true) == "29:40" && std::string(hc_status_text(&g_hs)) == "沐浴前");
    CK(hc_remote_select("停止", true) && g_hs.mode == HEATER_MODE_NONE);                                        /* 冷卻結束: 停止立刻有效 */
    hc_panel_mode(HEATER_MODE_HEAT); heater_logic_tick(&g_hs, &g_hc, 600); hc_panel_stop();                    /* 沐浴前 強制冷卻中 */
    CK(heater_logic_cooling(&g_hs) && hc_remote_select("沐浴中", true) && g_hs.sub == HEATER_SUB_HEAT_IN && heater_logic_cooling(&g_hs));
    heater_logic_tick(&g_hs, &g_hc, 30);
    CK(!heater_logic_cooling(&g_hs) && hc_panel_stop() && g_hs.mode == HEATER_MODE_NONE);
    /* ---- 24HR 智能: 每 N 小時只能 1 2 3 4 6 8 12; 運行時倒數常亮, 等待時與圖示一起閃爍 ---- */
    hc_boot(); hc_defaults_all(); hc_work_begin();
    g_whc.h24_every_h = 12; hc_step(F_H24_EVERY, +1); CK(g_whc.h24_every_h == 12);
    hc_step(F_H24_EVERY, -1); CK(g_whc.h24_every_h == 8);
    hc_step(F_H24_EVERY, -1); CK(g_whc.h24_every_h == 6);
    hc_step(F_H24_EVERY, -1); CK(g_whc.h24_every_h == 4);
    hc_step(F_H24_EVERY, -1); CK(g_whc.h24_every_h == 3);
    hc_step(F_H24_EVERY, -1); CK(g_whc.h24_every_h == 2);
    hc_step(F_H24_EVERY, -1); CK(g_whc.h24_every_h == 1);
    hc_step(F_H24_EVERY, -1); CK(g_whc.h24_every_h == 1);
    hc_step(F_H24_EVERY, +1); hc_step(F_H24_EVERY, +1); CK(g_whc.h24_every_h == 3);
    g_whc.h24_run_min = 700; hc_step(F_H24_EVERY, -1); CK(g_whc.h24_every_h == 2 && g_whc.h24_run_min <= 2 * 60 - 5);   /* 運行分鐘數不得超過週期 */
    hc_boot(); hc_defaults_all(); g_hc.h24_smart = true; g_hc.h24_every_h = 3; g_hc.h24_run_min = 30;
    hc_panel_mode(HEATER_MODE_24HR);
    CK(!hc_wait24(&g_hs) && hc_time_text(&g_hs, true) == "30:00");
    CK(hc_time_text(&g_hs, false) != "" && hc_time_text(&g_hs, false) == hc_time_text(&g_hs, true));               /* 運行: 不閃爍 */
    heater_logic_tick(&g_hs, &g_hc, 1800);
    CK(hc_wait24(&g_hs) && hc_time_text(&g_hs, true) == "2:30:00" && hc_time_text(&g_hs, false) == "");            /* 等待: 倒數閃爍 (熄滅階段為空白) */
    heater_logic_tick(&g_hs, &g_hc, 9000);
    CK(!hc_wait24(&g_hs) && g_hs.sub == HEATER_SUB_24_RUN && hc_time_text(&g_hs, false) == "30:00");               /* 3 小時後再次運行 */
    /* ---- 匯流排輸出: 面板狀態 -> 目標 ---- */
    using namespace gh566_out;
    hc_boot(); hc_defaults_all();
    CK(hc_bus_target(&g_hs) == T_NONE);
    hc_panel_mode(HEATER_MODE_VENT);  CK(hc_bus_target(&g_hs) == T_WEAK);
    hc_panel_mode(HEATER_MODE_VENT);  CK(hc_bus_target(&g_hs) == T_STRONG);
    hc_panel_mode(HEATER_MODE_COOL);  CK(hc_bus_target(&g_hs) == T_COOL);
    hc_panel_stop();
    hc_panel_mode(HEATER_MODE_DRY);   CK(hc_bus_target(&g_hs) == T_DRY);
    heater_logic_tick(&g_hs, &g_hc, 12); hc_panel_stop();                          /* 滿 10 秒按停止 -> 冷卻中 */
    CK(hc_bus_target(&g_hs) == T_COOLDOWN);
    heater_logic_tick(&g_hs, &g_hc, 30);   CK(hc_bus_target(&g_hs) == T_NONE);
    hc_panel_mode(HEATER_MODE_HEAT);  CK(hc_bus_target(&g_hs) == T_HEAT);
    hc_panel_mode(HEATER_MODE_HEAT);  CK(hc_bus_target(&g_hs) == T_BATH);
    hc_panel_stop();
    g_hc.h24_smart = true; g_hc.h24_every_h = 3; g_hc.h24_run_min = 30;
    hc_panel_mode(HEATER_MODE_24HR);  CK(hc_bus_target(&g_hs) == T_STRONG);          /* 24HR 運行 = 強換氣畫面 */
    heater_logic_tick(&g_hs, &g_hc, 1800); CK(hc_bus_target(&g_hs) == T_NONE);       /* 智能等待: 不送運轉 */
    heater_logic_tick(&g_hs, &g_hc, 9000); CK(hc_bus_target(&g_hs) == T_STRONG);     /* 下一次運行 */
    hc_panel_stop();
    /* 整合: 面板邏輯 + 序列器 (模擬 1 秒 = 約 97.66 個畫面) */
    {
        hc_boot(); hc_defaults_all(); Sequencer sq; Frame f;
        auto frames = [&](int n) { for (int i = 0; i < n; i++) f = sq.next(); };
        hc_panel_mode(HEATER_MODE_DRY); sq.set_target((uint8_t)hc_bus_target(&g_hs)); frames(1);
        CK(f.w1 == 0x2D && f.w2 == 0x00);
        heater_logic_tick(&g_hs, &g_hc, 12); frames(1172);
        hc_panel_stop(); sq.set_target((uint8_t)hc_bus_target(&g_hs)); frames(1);       /* 按停止 (已運轉 12 秒): 冷卻 */
        CK(f.n == 16 && f.w1 == 0x55 && f.w2 == 0x06 && heater_logic_cooling(&g_hs));
        heater_logic_tick(&g_hs, &g_hc, 30); sq.set_target((uint8_t)hc_bus_target(&g_hs)); frames(3000);
        CK(g_hs.mode == HEATER_MODE_NONE && f.n == 8 && f.w1 == 0x00);                   /* 約 30 秒後: 邏輯停止, 主機也回到待機 */
        sq.set_light(true); frames(1); CK(f.n == 8 && f.w1 == 0x40);                     /* 燈 (切換) = 0x40 */
    }
    /* 整合: 熱源之間直接切換 (不冷卻); 熱源 -> 換氣: 先冷卻再執行 */
    {
        hc_boot(); hc_defaults_all(); Sequencer sq; Frame f;
        auto frames = [&](int n) { for (int i = 0; i < n; i++) f = sq.next(); };
        auto push = [&]() { sq.set_light(g_hs.light); sq.set_target((uint8_t)hc_bus_target(&g_hs)); };
        hc_panel_mode(HEATER_MODE_DRY); push(); frames(1200); CK(f.w1 == 0x2D && f.w2 == 0x0D);
        hc_panel_mode(HEATER_MODE_HEAT); push(); frames(1);                                     /* 乾燥 -> 沐浴前: 直接切換 */
        CK(!heater_logic_cooling(&g_hs) && f.n == 16 && f.w1 == 0x78 && f.w2 == 0x00);
        frames(400); hc_panel_mode(HEATER_MODE_HEAT); push(); frames(1);                        /* 沐浴前 -> 沐浴中: 直接切換 */
        CK(!heater_logic_cooling(&g_hs) && f.w1 == 0x1E && f.w2 == 0x00);
        frames(1200); hc_panel_mode(HEATER_MODE_DRY); push(); frames(1);                        /* 沐浴中 -> 乾燥: 直接切換 */
        CK(!heater_logic_cooling(&g_hs) && f.w1 == 0x2D && f.w2 == 0x00);
        frames(500); hc_panel_mode(HEATER_MODE_VENT); push(); frames(1);                        /* 乾燥 -> 換氣: 先冷卻 */
        CK(heater_logic_cooling(&g_hs) && heater_logic_cooling_seconds(&g_hs) == 30 && f.n == 16 && f.w1 == 0x55 && f.w2 == 0x06 && g_hs.mode == HEATER_MODE_VENT);
        frames(2843); heater_logic_tick(&g_hs, &g_hc, 30); push();                              /* 冷卻 (約 29 秒) 結束 */
        frames(5); CK(!heater_logic_cooling(&g_hs) && f.n == 16 && f.w1 == 0xE1 && f.w2 == 0x00);   /* 之後才是換氣 */
        hc_panel_light(); push(); frames(1); CK((f.w2 & 0x40) != 0);                              /* 燈 (切換): 位元 0x40 */
        hc_panel_light(); push(); frames(1); CK((f.w2 & 0x40) == 0);
    }
    /* ---- 運轉中禁止韌體更新 ---- */
    hc_boot(); hc_defaults_all();
    CK(!hc_ota_blocked(false) && hc_ota_blocked(true));                           /* 停止但主機未回到待機 (散熱中): 鎖定 */
    hc_panel_mode(HEATER_MODE_VENT); CK(hc_ota_blocked(false));                    /* 運轉中: 鎖定 */
    hc_panel_stop(); CK(!hc_ota_blocked(false));                                   /* 換氣停止 (非熱源): 立即解除 */
    g_hc.h24_smart = true; g_hc.h24_every_h = 3; g_hc.h24_run_min = 30;
    hc_panel_mode(HEATER_MODE_24HR); heater_logic_tick(&g_hs, &g_hc, 1800);
    CK(hc_wait24(&g_hs) && hc_ota_blocked(false));                                 /* 24HR 智能等待也算運轉中 */
    hc_panel_stop(); CK(!hc_ota_blocked(false));
    printf("header OK\n");
    return 0;
}
