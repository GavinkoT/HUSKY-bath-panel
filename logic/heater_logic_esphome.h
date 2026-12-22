#pragma once
// 自動產生, 請勿手改 (由 tools/make_header.py 從 logic/core/heater_logic.{h,c} 與 logic/helpers.h 合併)
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string>
#include <cmath>
#include "gh566_out.h"

/**
 * 暖風機功能邏輯 (純 C, 不依賴 LVGL / ESP-IDF, 可在電腦上直接單元測試)
 *
 * 規則:
 *   - 換氣 / 暖房 / 涼風 / 乾燥 / 24HR  五選一, 不能同時 ON
 *   - 按鈕 ON 時再點一次不會 OFF (只能用「停止」或點其他功能鍵切換), 例外:
 *       換氣:  第 1 次 = 換氣, 第 2 次 = 換氣強, 第 3 次 = 回到換氣 (倒數重新計算)
 *       暖房:  智能 OFF: 第 1 次 = 沐浴前, 第 2 次 = 沐浴中, 第 3 次 = 回到沐浴前 (各自倒數)
 *              智能 ON : 沐浴前 + 沐浴中 合併成一段倒數, 再點沒有變化
 *   - 24HR: 智能 OFF = 連續運轉 24 小時 (倒數); 智能 ON = 每 N 小時運行 M 分鐘 (週期循環)
 *   - 燈光 完全獨立控制: 停止鍵只停五個模式, 不影響燈光 (燈只能由燈按鈕開關)
 *   - 冷卻中: 乾燥 / 暖房(沐浴前、沐浴中) 最後 30 秒; 停止鍵與時間 +/- 都無效 (凍結), 停止鍵顯示「冷卻中」, TIMER 只顯示秒數閃爍
 *   - 強制冷卻: 乾燥 / 暖房 連續運轉滿 10 秒後, 按停止鍵 -> 不會立刻停, 而是剩餘時間改為 30 秒進入「冷卻中」,
 *               冷卻結束自動停止。運轉不到 10 秒按停止 -> 立刻停止。變換模式 (切換功能 / 沐浴前 <-> 沐浴中) 不受此限; 熱源 (乾燥 / 暖房) 之間切換 (沐浴前 / 沐浴中 / 乾燥) 直接進行, 不冷卻; 熱源切到換氣 / 涼風 / 24HR -> 先冷卻 30 秒 (冷卻鎖) 再執行新功能; 冷卻中變換模式 -> 直接進入新模式並重新計時, 但冷卻鎖照舊走完剩餘秒數 (停止鍵 / 時間 +/- 無效, 停止鍵顯示冷卻中), 冷卻結束後停止鍵立刻有效
 *   - 倒數結束自動停止該模式; ION 徽章只在涼風 / 乾燥運轉時顯示
 *   - 機器停止滿 300 秒, 停止鍵顯示「待機中」
 */
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    HEATER_MODE_NONE = -1,
    HEATER_MODE_VENT = 0,       /* 換氣 */
    HEATER_MODE_HEAT,           /* 暖房 */
    HEATER_MODE_COOL,           /* 涼風 */
    HEATER_MODE_DRY,            /* 乾燥 */
    HEATER_MODE_24HR,           /* 24HR */
    HEATER_MODE_COUNT
} heater_mode_t;

/* 子狀態 (heater_state_t.sub) */
#define HEATER_SUB_VENT_NORMAL  0
#define HEATER_SUB_VENT_STRONG  1   /* 換氣強 */
#define HEATER_SUB_HEAT_PRE     0   /* 沐浴前 (智能 ON 時只會是 0, 合併計算) */
#define HEATER_SUB_HEAT_IN      1   /* 沐浴中 */
#define HEATER_SUB_24_RUN       0   /* 24HR 智能: 運行中 */
#define HEATER_SUB_24_WAIT      1   /* 24HR 智能: 等待下一次運行 (輸出關閉) */

/* 計時器上限 (分鐘) */
#define HEATER_MAX_MIN_VENT     720     /* 換氣 / 換氣強 12 小時 */
#define HEATER_MAX_MIN_COOL     720     /* 涼風 12 小時 */
#define HEATER_MAX_MIN_DRY      360     /* 乾燥 6 小時 */
#define HEATER_MAX_MIN_HEAT     180     /* 暖房 3 小時 (沐浴前 + 沐浴中 合計) */
#define HEATER_MIN_MIN          5
#define HEATER_STEP_MIN         5       /* 計時器頁每次加減 */

#define HEATER_ADJUST_STEP_MIN  10      /* 首頁上 / 下鍵每次調整的分鐘數 */
#define HEATER_ADJUST_FLOOR_S   60      /* 下鍵最低只會減到 1 分鐘 */
#define HEATER_COOLING_S        30      /* 乾燥 / 暖房最後幾秒進入「冷卻中」 */
#define HEATER_FORCE_AFTER_S    10      /* 乾燥 / 暖房 運轉滿幾秒後, 按停止會強制先冷卻 (冷卻長度 = HEATER_COOLING_S) */
#define HEATER_STANDBY_LABEL_S  5       /* 停止滿幾秒後, 停止鍵顯示「待機中」 */
#define HEATER_LIGHT_TOGGLE     1       /* 1: 燈再點可關; 0: 只能用停止關 */

/* 使用者可設定的計時器 (儲存在 NVS) */
typedef struct {
    uint16_t vent_min;              /* 換氣 */
    uint16_t vent2_min;             /* 換氣強 */
    uint16_t cool_min;              /* 涼風 */
    uint16_t dry_min;               /* 乾燥 */
    uint16_t heat_pre_min[2];       /* 沐浴前: [0] 智能 OFF, [1] 智能 ON */
    uint16_t heat_in_min[2];        /* 沐浴中: [0] 智能 OFF, [1] 智能 ON */
    bool     heat_smart;
    uint16_t h24_every_h;           /* 24HR 智能: 每 N 小時, 只能是 1 2 3 4 6 8 12 (24 / N 次, 24 小時內) */
    uint16_t h24_run_min;           /* 24HR 智能: 運行 M 分鐘 */
    bool     h24_smart;
    uint16_t filter_limit_h;        /* 濾網計時設定 (小時) */
} heater_cfg_t;

typedef struct {
    heater_mode_t mode;             /* 目前的模式, 沒有 = HEATER_MODE_NONE */
    uint8_t       sub;              /* 子狀態, 意義依模式而定 (見 HEATER_SUB_*) */
    bool          smart;            /* 啟動當下的「智能」旗標 (暖房 / 24HR); 運轉中不受設定變更影響 */
    bool          light;            /* 燈光 */
    uint32_t      remain_s;         /* 目前階段的剩餘秒數; 0 = 沒有倒數 (沒有模式) */
    uint32_t      idle_s;           /* 機器停止後經過的秒數 (飽和) */
    uint32_t      smart_pre_s;      /* 暖房智能: 「沐浴前」階段剩餘秒數, 倒數到 0 才進入沐浴中 (永遠先沐浴前, 不受時間 +/- 影響) */
    uint32_t      h24_total_s;      /* 24HR 智能: 24 小時視窗剩餘秒數, 到 0 結束 (24 / 每 N 小時 = 啟動次數) */
    uint32_t      h24_period_s;     /* 24HR 智能: 啟動當下記錄的週期 (每 N 小時, 由第一次啟動起算) */
    uint32_t      h24_run_s;        /* 24HR 智能: 啟動當下記錄的每次運行秒數 */
    uint8_t       lock_s;           /* 冷卻鎖: 冷卻中變換模式時, 把剩餘冷卻秒數帶到新模式; > 0 期間停止鍵與時間 +/- 無效 */
    uint8_t       heat_s;           /* 乾燥 / 暖房 連續運轉秒數 (飽和 255; 切換到其他模式或停止歸零; 暖房 <-> 乾燥 延續) */
} heater_state_t;

/* 輸出通道 (bit)。目前實體只有一路繼電器 (GPIO40)。 */
#define HEATER_OUT_RELAY0   (1u << 0)

static inline void heater_cfg_defaults(heater_cfg_t *c);
static inline void heater_cfg_sanitize(heater_cfg_t *c);          /* 夾到合法範圍, 並確保暖房合計 <= 3 小時 */

static inline void heater_logic_init(heater_state_t *s);

/* 以下函式回傳「狀態是否有改變」 */
static inline bool heater_logic_tap_mode(heater_state_t *s, const heater_cfg_t *cfg, heater_mode_t m);
static inline bool heater_logic_tap_light(heater_state_t *s);
static inline bool heater_logic_tap_stop(heater_state_t *s);      /* 冷卻中無效; 乾燥 / 暖房運轉滿 10 秒 -> 進入強制冷卻 30 秒而非立刻停止 */
static inline bool heater_logic_adjust_time(heater_state_t *s, int steps);   /* steps: +1 上鍵 / -1 下鍵 (冷卻中仍有效) */
static inline bool heater_logic_tick(heater_state_t *s, const heater_cfg_t *cfg, uint32_t seconds);   /* 每秒呼叫; 階段 / 模式改變時回傳 true */

static inline bool     heater_logic_cooling(const heater_state_t *s);
static inline uint32_t heater_logic_cooling_seconds(const heater_state_t *s);   /* 冷卻中要顯示的秒數 (非冷卻中 = 0) */         /* 乾燥 / 暖房最後 30 秒 (含按停止後的強制冷卻) */
static inline bool     heater_logic_standby_label(const heater_state_t *s);   /* 停止滿 300 秒 */
static inline bool     heater_logic_ion_visible(const heater_state_t *s);
static inline bool     heater_logic_running(const heater_state_t *s);         /* 輸出作用中 (24HR 智能等待時不算) */
static inline uint32_t heater_logic_default_seconds(const heater_cfg_t *cfg, heater_mode_t m, uint8_t sub);

/* 依目前狀態算出要驅動的輸出通道 (對應表在 heater_logic.c 的 k_mode_outputs) */
static inline uint8_t     heater_logic_output_mask(const heater_state_t *s);
static inline const char *heater_mode_name(heater_mode_t m);

// ---------------- heater_logic.c ----------------

/*
 * 各功能驅動哪些輸出通道。請依實際接線修改這兩個表。
 * 預設: 只有一路繼電器 (GPIO40), 任何模式 (含 24HR 運行中) 運轉時吸合, 停止 / 全部 OFF 時釋放;
 *       燈光尚未接線 (0)。
 */
static const uint8_t k_mode_outputs[HEATER_MODE_COUNT] = {
    HEATER_OUT_RELAY0,  /* VENT */
    HEATER_OUT_RELAY0,  /* HEAT */
    HEATER_OUT_RELAY0,  /* COOL */
    HEATER_OUT_RELAY0,  /* DRY  */
    HEATER_OUT_RELAY0,  /* 24HR */
};
static const uint8_t k_light_outputs = 0;

static bool mode_valid(heater_mode_t m)
{
    return (int)m >= 0 && (int)m < (int)HEATER_MODE_COUNT;
}

static uint16_t clamp16(int v, int lo, int hi)
{
    if (v < lo) v = lo;
    if (v > hi) v = hi;
    return (uint16_t)v;
}

/* ---------------------------------------------------------------- 設定 */
static inline void heater_cfg_defaults(heater_cfg_t *c)
{
    if (!c) return;
    c->vent_min = 30;
    c->vent2_min = 30;
    c->cool_min = 180;
    c->dry_min = 180;
    c->heat_pre_min[0] = 30;  c->heat_in_min[0] = 30;     /* 智能 OFF: 各自計算 (合計 1 小時) */
    c->heat_pre_min[1] = 15;  c->heat_in_min[1] = 15;     /* 智能 ON: 合併計算, 初始各 15 分 */
    c->heat_smart = false;
    c->h24_every_h = 12;
    c->h24_run_min = 30;
    c->h24_smart = false;
    c->filter_limit_h = 720;
}

/* 24HR 智能「每 N 小時」: 只能是 1 2 3 4 6 8 12, 其他值取最接近者 (相同距離取較小) */
static uint16_t h24_snap(uint16_t v)
{
    static const uint16_t ok[] = {1, 2, 3, 4, 6, 8, 12};
    uint16_t best = ok[0];
    for (unsigned i = 0; i < sizeof ok / sizeof ok[0]; i++) {
        const int d = (int)v - (int)ok[i], b = (int)v - (int)best;
        if ((d < 0 ? -d : d) < (b < 0 ? -b : b)) best = ok[i];
    }
    return best;
}

static inline void heater_cfg_sanitize(heater_cfg_t *c)
{
    if (!c) return;
    c->vent_min  = clamp16(c->vent_min,  HEATER_MIN_MIN, HEATER_MAX_MIN_VENT);
    c->vent2_min = clamp16(c->vent2_min, HEATER_MIN_MIN, HEATER_MAX_MIN_VENT);
    c->cool_min  = clamp16(c->cool_min,  HEATER_MIN_MIN, HEATER_MAX_MIN_COOL);
    c->dry_min   = clamp16(c->dry_min,   HEATER_MIN_MIN, HEATER_MAX_MIN_DRY);
    for (int i = 0; i < 2; i++) {
        c->heat_pre_min[i] = clamp16(c->heat_pre_min[i], HEATER_MIN_MIN, HEATER_MAX_MIN_HEAT - HEATER_MIN_MIN);
        c->heat_in_min[i]  = clamp16(c->heat_in_min[i],  HEATER_MIN_MIN, HEATER_MAX_MIN_HEAT - HEATER_MIN_MIN);
        if (c->heat_pre_min[i] + c->heat_in_min[i] > HEATER_MAX_MIN_HEAT) {      /* 合計不得超過 3 小時 */
            c->heat_in_min[i] = (uint16_t)(HEATER_MAX_MIN_HEAT - c->heat_pre_min[i]);
        }
    }
    c->h24_every_h = h24_snap(c->h24_every_h);            /* 只允許 24 的因數: 1 2 3 4 6 8 12 */
    c->h24_run_min = clamp16(c->h24_run_min, HEATER_MIN_MIN, c->h24_every_h * 60 - HEATER_MIN_MIN);
    c->filter_limit_h = clamp16(c->filter_limit_h, 10, 9990);
}

static inline uint32_t heater_logic_default_seconds(const heater_cfg_t *cfg, heater_mode_t m, uint8_t sub)
{
    if (!cfg) return 0;
    switch (m) {
    case HEATER_MODE_VENT:
        return (uint32_t)(sub == HEATER_SUB_VENT_STRONG ? cfg->vent2_min : cfg->vent_min) * 60u;
    case HEATER_MODE_HEAT:
        if (cfg->heat_smart) return (uint32_t)(cfg->heat_pre_min[1] + cfg->heat_in_min[1]) * 60u;     /* 合併 */
        return (uint32_t)(sub == HEATER_SUB_HEAT_IN ? cfg->heat_in_min[0] : cfg->heat_pre_min[0]) * 60u;
    case HEATER_MODE_COOL:
        return (uint32_t)cfg->cool_min * 60u;
    case HEATER_MODE_DRY:
        return (uint32_t)cfg->dry_min * 60u;
    case HEATER_MODE_24HR:
        return cfg->h24_smart ? (uint32_t)cfg->h24_run_min * 60u : 24u * 3600u;
    default:
        return 0;
    }
}

/* ---------------------------------------------------------------- 狀態 */
static inline void heater_logic_init(heater_state_t *s)
{
    if (!s) return;
    s->mode = HEATER_MODE_NONE;
    s->sub = 0;
    s->smart = false;
    s->light = false;
    s->remain_s = 0;
    s->idle_s = 0;
    s->heat_s = 0;
    s->smart_pre_s = 0;
    s->h24_total_s = s->h24_period_s = s->h24_run_s = 0;
    s->lock_s = 0;
}

static void start_mode(heater_state_t *s, const heater_cfg_t *cfg, heater_mode_t m, uint8_t sub)
{
    const bool was_heating = (s->mode == HEATER_MODE_HEAT || s->mode == HEATER_MODE_DRY);
    const bool was_cooling = heater_logic_cooling(s);          /* 冷卻中變換模式: 新模式重新計時, 但冷卻鎖照舊走完 */
    uint32_t carry = heater_logic_cooling_seconds(s);
    /* 熱源 (乾燥 / 暖房) 切到換氣 / 涼風 / 24HR: 先進入 30 秒冷卻 (冷卻鎖), 冷卻後才進入新功能; 熱源之間 (沐浴前 / 沐浴中 / 乾燥) 直接切換, 不冷卻 */
    if (!was_cooling && was_heating && !(m == HEATER_MODE_HEAT || m == HEATER_MODE_DRY)) carry = HEATER_COOLING_S;
    s->mode = m;
    s->sub = sub;
    s->smart = (m == HEATER_MODE_HEAT) ? cfg->heat_smart : (m == HEATER_MODE_24HR) ? cfg->h24_smart : false;
    s->smart_pre_s = 0;
    s->h24_total_s = s->h24_period_s = s->h24_run_s = 0;
    s->lock_s = (uint8_t)(carry > HEATER_COOLING_S ? HEATER_COOLING_S : carry);
    if (m == HEATER_MODE_HEAT && s->smart) {        /* 暖房智能: 沐浴前 -> 沐浴中 自動接續, 永遠先沐浴前 */
        s->sub = HEATER_SUB_HEAT_PRE;
        s->smart_pre_s = (uint32_t)cfg->heat_pre_min[1] * 60u;
    }
    if (m == HEATER_MODE_24HR && s->smart) {        /* 24HR 智能: 立即運轉, 之後每 N 小時 (由啟動時刻起算) 再運轉, 24 小時內共 24/N 次 */
        s->sub = HEATER_SUB_24_RUN;
        s->h24_total_s = 24u * 3600u;
        s->h24_period_s = (uint32_t)cfg->h24_every_h * 3600u;
        s->h24_run_s = (uint32_t)cfg->h24_run_min * 60u;
    }
    s->remain_s = heater_logic_default_seconds(cfg, m, sub);
    s->idle_s = 0;
    if (was_cooling || !(was_heating && (m == HEATER_MODE_HEAT || m == HEATER_MODE_DRY))) s->heat_s = 0;   /* 非冷卻中: 沐浴前 <-> 沐浴中 <-> 乾燥 連續運轉時間延續; 冷卻中變換: 歸零 */
}

static inline bool heater_logic_tap_mode(heater_state_t *s, const heater_cfg_t *cfg, heater_mode_t m)
{
    if (!s || !cfg || !mode_valid(m)) return false;
    if (s->mode != m) {                         /* 五選一: 點新的模式 -> 取代原本的 */
        start_mode(s, cfg, m, 0);
        return true;
    }
    switch (m) {                                /* 已 ON 再點: 預設沒有變化 (不會 OFF) */
    case HEATER_MODE_VENT:                      /* 換氣 <-> 換氣強, 倒數重新計算 */
        start_mode(s, cfg, m, s->sub == HEATER_SUB_VENT_STRONG ? HEATER_SUB_VENT_NORMAL : HEATER_SUB_VENT_STRONG);
        return true;
    case HEATER_MODE_HEAT:                      /* 智能 OFF: 沐浴前 <-> 沐浴中; 智能 ON: 合併, 沒有變化 */
        if (s->smart) return false;
        start_mode(s, cfg, m, s->sub == HEATER_SUB_HEAT_IN ? HEATER_SUB_HEAT_PRE : HEATER_SUB_HEAT_IN);
        return true;
    default:
        return false;
    }
}

static inline bool heater_logic_tap_light(heater_state_t *s)
{
    if (!s) return false;
#if HEATER_LIGHT_TOGGLE
    s->light = !s->light;
    return true;
#else
    if (s->light) return false;
    s->light = true;
    return true;
#endif
}

static bool natural_cooling(const heater_state_t *s)
{
    return s && (s->mode == HEATER_MODE_HEAT || s->mode == HEATER_MODE_DRY) &&
           s->remain_s > 0 && s->remain_s <= HEATER_COOLING_S;
}

static inline bool heater_logic_cooling(const heater_state_t *s)
{
    return natural_cooling(s) || (s && s->mode != HEATER_MODE_NONE && s->lock_s > 0);
}

static inline uint32_t heater_logic_cooling_seconds(const heater_state_t *s)
{
    if (!heater_logic_cooling(s)) return 0;
    const uint32_t a = natural_cooling(s) ? s->remain_s : 0;
    return a > s->lock_s ? a : s->lock_s;
}

static inline bool heater_logic_tap_stop(heater_state_t *s)
{
    if (!s) return false;
    if (heater_logic_cooling(s)) return false;  /* 冷卻中: 停止鍵無效 */
    if ((s->mode == HEATER_MODE_HEAT || s->mode == HEATER_MODE_DRY) &&      /* 運轉滿 10 秒: 強制先冷卻 30 秒, 結束後自動停止 */
        s->heat_s >= HEATER_FORCE_AFTER_S && s->remain_s > HEATER_COOLING_S) {
        s->remain_s = HEATER_COOLING_S;
        return true;
    }
    const bool changed = (s->mode != HEATER_MODE_NONE);     /* 燈光獨立: 停止鍵不動燈 */
    s->mode = HEATER_MODE_NONE;
    s->sub = 0;
    s->smart = false;
    s->remain_s = 0;
    s->heat_s = 0;
    s->smart_pre_s = 0;
    s->h24_total_s = s->h24_period_s = s->h24_run_s = 0;
    s->lock_s = 0;
    return changed;
}

static uint32_t adjust_limit_s(heater_mode_t m)
{
    switch (m) {
    case HEATER_MODE_VENT: return (uint32_t)HEATER_MAX_MIN_VENT * 60u;
    case HEATER_MODE_COOL: return (uint32_t)HEATER_MAX_MIN_COOL * 60u;
    case HEATER_MODE_DRY:  return (uint32_t)HEATER_MAX_MIN_DRY * 60u;
    case HEATER_MODE_HEAT: return (uint32_t)HEATER_MAX_MIN_HEAT * 60u;
    default:               return 0;            /* 24HR: 不調整 */
    }
}

static inline bool heater_logic_adjust_time(heater_state_t *s, int steps)
{
    if (!s || s->mode == HEATER_MODE_NONE || s->remain_s == 0) return false;
    if (heater_logic_cooling(s)) return false;          /* 冷卻中: 時間 +/- 凍結 */
    const int64_t hi = adjust_limit_s(s->mode);
    if (hi == 0) return false;
    int64_t v = (int64_t)s->remain_s + (int64_t)steps * HEATER_ADJUST_STEP_MIN * 60;
    if (v > hi) v = hi;
    if (v < HEATER_ADJUST_FLOOR_S) v = HEATER_ADJUST_FLOOR_S;
    if (s->mode == HEATER_MODE_HEAT && s->smart && s->sub == HEATER_SUB_HEAT_PRE && v < (int64_t)s->smart_pre_s + 60)
        v = (int64_t)s->smart_pre_s + 60;                /* 智能: 時間 -/+ 不會跳過沐浴前 */
    /* 下鍵不會讓剩餘時間變多; 上鍵不會讓剩餘時間變少 */
    if (steps < 0 && v > (int64_t)s->remain_s) v = s->remain_s;
    if (steps > 0 && v < (int64_t)s->remain_s) v = s->remain_s;
    if ((uint32_t)v == s->remain_s) return false;
    s->remain_s = (uint32_t)v;
    return true;
}

static inline bool heater_logic_tick(heater_state_t *s, const heater_cfg_t *cfg, uint32_t seconds)
{
    if (!s || !cfg) return false;
    bool changed = false;
    while (seconds--) {
        if (s->mode == HEATER_MODE_NONE) {
            if (s->idle_s < UINT32_MAX) s->idle_s++;
            continue;
        }
        s->idle_s = 0;
        if (s->mode == HEATER_MODE_HEAT || s->mode == HEATER_MODE_DRY) { if (s->heat_s < 255) s->heat_s++; }
        else s->heat_s = 0;
        if (s->lock_s > 0 && --s->lock_s == 0) s->heat_s = 0;      /* 冷卻鎖結束: 視為剛冷卻完, 停止鍵立刻有效 */
        if (s->remain_s > 1) {
            s->remain_s--;
            if (s->mode == HEATER_MODE_HEAT && s->smart && s->sub == HEATER_SUB_HEAT_PRE) {   /* 智能暖房: 沐浴前走完才換沐浴中 */
                if (s->smart_pre_s > 0) s->smart_pre_s--;
                if (s->smart_pre_s == 0) s->sub = HEATER_SUB_HEAT_IN;
            }
            if (s->mode == HEATER_MODE_24HR && s->smart && s->h24_total_s > 0) s->h24_total_s--;
            continue;
        }
        if (s->mode == HEATER_MODE_24HR && s->smart && s->h24_total_s > 0) s->h24_total_s--;
        /* 這一階段結束 */
        if (s->mode == HEATER_MODE_24HR && s->smart) {
            if (s->sub == HEATER_SUB_24_RUN && s->h24_total_s > 0) {      /* 運行結束 -> 等待下一次 (週期由運行開始起算) */
                const uint32_t period = s->h24_period_s, run = s->h24_run_s;
                s->sub = HEATER_SUB_24_WAIT;
                s->remain_s = period > run + 60u ? period - run : 60u;
                if (s->remain_s > s->h24_total_s) s->remain_s = s->h24_total_s;
            } else if (s->sub == HEATER_SUB_24_WAIT && s->h24_total_s > 0) {   /* 等待結束 -> 開始下一次運行 */
                s->sub = HEATER_SUB_24_RUN;
                s->remain_s = s->h24_run_s;
                if (s->remain_s > s->h24_total_s) s->remain_s = s->h24_total_s;
            } else {                                    /* 24 小時視窗結束: 自動停止 */
                s->mode = HEATER_MODE_NONE;
                s->sub = 0;
                s->smart = false;
                s->remain_s = 0;
                s->heat_s = 0;
                s->smart_pre_s = 0;
                s->h24_total_s = s->h24_period_s = s->h24_run_s = 0;
                s->lock_s = 0;
            }
        } else {                                        /* 倒數結束: 自動停止該模式 (燈不受影響) */
            s->mode = HEATER_MODE_NONE;
            s->sub = 0;
            s->smart = false;
            s->remain_s = 0;
            s->heat_s = 0;
            s->smart_pre_s = 0;
            s->h24_total_s = s->h24_period_s = s->h24_run_s = 0;
            s->lock_s = 0;
        }
        changed = true;
    }
    return changed;
}

static inline bool heater_logic_standby_label(const heater_state_t *s)
{
    return s && s->mode == HEATER_MODE_NONE && s->idle_s >= HEATER_STANDBY_LABEL_S;
}

static inline bool heater_logic_ion_visible(const heater_state_t *s)
{
    return s && (s->mode == HEATER_MODE_COOL || s->mode == HEATER_MODE_DRY);
}

static inline bool heater_logic_running(const heater_state_t *s)
{
    return s && s->mode != HEATER_MODE_NONE && !(s->mode == HEATER_MODE_24HR && s->sub == HEATER_SUB_24_WAIT);
}

static inline uint8_t heater_logic_output_mask(const heater_state_t *s)
{
    if (!s) return 0;
    uint8_t mask = 0;
    if (heater_logic_running(s)) mask |= k_mode_outputs[s->mode];
    if (s->light) mask |= k_light_outputs;
    return mask;
}

static inline const char *heater_mode_name(heater_mode_t m)
{
    switch (m) {
    case HEATER_MODE_VENT: return "VENT(換氣)";
    case HEATER_MODE_HEAT: return "HEAT(暖房)";
    case HEATER_MODE_COOL: return "COOL(涼風)";
    case HEATER_MODE_DRY:  return "DRY(乾燥)";
    case HEATER_MODE_24HR: return "24HR";
    default:               return "NONE";
    }
}

// ---------------- ESPHome 面板輔助 (全域狀態、文字、遠端規則) ----------------
static heater_state_t g_hs;
static heater_cfg_t g_hc;

static inline void hc_boot(void)
{
    heater_cfg_defaults(&g_hc);
    heater_logic_init(&g_hs);
}

/* 倒數顯示: 冷卻中只顯示秒數 (閃爍時為空白); 24HR 智能: 運行時照常顯示, 等待時與圖示一起閃爍 */
static inline std::string hc_time_text(const heater_state_t *s, bool blink_on)
{
    char b[16] = "";
    if (s->mode == HEATER_MODE_NONE) return "";
    if (heater_logic_cooling(s)) {
        if (!blink_on) return "";
        snprintf(b, sizeof b, "%02u", (unsigned)heater_logic_cooling_seconds(s));
        return b;
    }
    if (s->mode == HEATER_MODE_24HR && s->smart && s->sub == HEATER_SUB_24_WAIT && !blink_on) return "";   /* 等待: 倒數與 24HR 圖示同步閃爍 */
    const uint32_t t = s->remain_s;
    if (t >= 3600) snprintf(b, sizeof b, "%u:%02u:%02u", (unsigned)(t / 3600), (unsigned)(t / 60 % 60), (unsigned)(t % 60));
    else           snprintf(b, sizeof b, "%02u:%02u", (unsigned)(t / 60), (unsigned)(t % 60));
    return b;
}

/* 目前狀態 (給 Home Assistant 文字感測器) */
static inline const char *hc_status_text(const heater_state_t *s)
{
    if (s->mode != HEATER_MODE_NONE && heater_logic_cooling(s)) return "冷卻中";      /* 含冷卻中變換模式後延續的冷卻鎖 */
    switch (s->mode) {
    case HEATER_MODE_VENT: return s->sub == HEATER_SUB_VENT_STRONG ? "換氣強" : "換氣";
    case HEATER_MODE_HEAT:
        if (heater_logic_cooling(s)) return "冷卻中";
        return s->sub == HEATER_SUB_HEAT_IN ? "沐浴中" : "沐浴前";
    case HEATER_MODE_COOL: return "涼風";
    case HEATER_MODE_DRY:  return heater_logic_cooling(s) ? "冷卻中" : "乾燥";
    case HEATER_MODE_24HR: return s->smart && s->sub == HEATER_SUB_24_WAIT ? "24HR 等待" : "24HR";
    default:               return heater_logic_standby_label(s) ? "待機中" : "停止";
    }
}

/* 面板 (本機) 的操作: 規則與原 ESP-IDF 版完全相同 */
static inline bool hc_panel_mode(heater_mode_t m)   { return heater_logic_tap_mode(&g_hs, &g_hc, m); }
static inline bool hc_panel_light(void)             { return heater_logic_tap_light(&g_hs); }
static inline bool hc_panel_stop(void)              { return heater_logic_tap_stop(&g_hs); }
static inline bool hc_panel_adjust(int steps)       { return heater_logic_adjust_time(&g_hs, steps); }

/* Home Assistant (遠端) 的操作:
 *  - 暖房 / 乾燥 需要「允許遠端加熱」開啟才會動作 (預設關閉)
 *  - 開關重複 ON 不會觸發「換氣 <-> 換氣強」「沐浴前 <-> 沐浴中」的循環; 切換子狀態請用專用按鈕
 *  - 停止 / 關閉: 遵守冷卻規則 (運轉滿 10 秒後先冷卻 30 秒) */
static inline bool hc_remote_mode(heater_mode_t m, bool allow_heat)
{
    if ((m == HEATER_MODE_HEAT || m == HEATER_MODE_DRY) && !allow_heat) return false;
    if (g_hs.mode == m) return false;
    return heater_logic_tap_mode(&g_hs, &g_hc, m);
}
static inline bool hc_remote_sub(heater_mode_t m, uint8_t sub, bool allow_heat)
{
    if ((m == HEATER_MODE_HEAT || m == HEATER_MODE_DRY) && !allow_heat) return false;
    bool ch = false;
    if (g_hs.mode != m) ch = heater_logic_tap_mode(&g_hs, &g_hc, m);
    if (g_hs.mode == m && g_hs.sub != sub && !g_hs.smart) ch = heater_logic_tap_mode(&g_hs, &g_hc, m) || ch;
    return ch;
}
static inline bool hc_remote_light(bool on)
{
    if (g_hs.light == on) return false;
    return heater_logic_tap_light(&g_hs);
}

/* Wi-Fi 圖示色階 (同原版 panel_utils.c): 0 = 未連線(白), 1..4 = 訊號由弱到強(綠) */
static inline int hc_wifi_level(bool connected, int rssi_dbm)
{
    if (!connected) return 0;
    if (rssi_dbm >= -55) return 4;
    if (rssi_dbm >= -65) return 3;
    if (rssi_dbm >= -75) return 2;
    return 1;
}
static inline uint32_t hc_wifi_color(int level)
{
    switch (level) {
    case 4:  return 0x5CFF9A;
    case 3:  return 0x1FD66B;
    case 2:  return 0x00A850;
    case 1:  return 0x00743A;
    default: return 0xEEF2F6;
    }
}

// ================= 階段 2: 螢幕設定 / 設定頁欄位 / 儲存 / 運轉時間 / 天氣 / 時間日期文字 =================
typedef struct { uint8_t brightness; bool standby_on; uint16_t standby_s; bool sleep_on; uint16_t sleep_s; } hc_screen_t;
static hc_screen_t g_sc = {60, true, 60, true, 120};

#define HC_MAGIC 0x5A31
/* 設定頁可調欄位 (數值) */
enum { F_VENT = 0, F_VENT2, F_COOL, F_DRY, F_PRE0, F_IN0, F_PRE1, F_IN1, F_H24_EVERY, F_H24_RUN, F_FILTER,
       F_STBY_S, F_SLEEP_S, F_BRIGHT, F_COUNT, F_PRE_CUR = 100, F_IN_CUR = 101 /* 依目前「智能」旗標選 [0] / [1] */ };
/* 開關欄位 */
enum { T_HEAT_SMART = 0, T_H24_SMART, T_STBY_ON, T_SLEEP_ON };

static heater_cfg_t g_whc;      /* 設定頁工作副本: 按「儲存」才寫回 g_hc / g_sc, 「返回」放棄 */
static hc_screen_t g_wsc;

static inline void hc_screen_defaults(void) { g_sc.brightness = 60; g_sc.standby_on = true; g_sc.standby_s = 60; g_sc.sleep_on = true; g_sc.sleep_s = 120; }
static inline int hc_clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline void hc_screen_sanitize_p(hc_screen_t *c)
{
    c->brightness = (uint8_t)hc_clampi(c->brightness, 10, 100);
    c->standby_s = (uint16_t)hc_clampi(c->standby_s, 10, 1800);
    c->sleep_s = (uint16_t)hc_clampi(c->sleep_s, 10, 3600);
}
static inline void hc_screen_sanitize(void) { hc_screen_sanitize_p(&g_sc); }
static inline void hc_defaults_all(void) { heater_cfg_defaults(&g_hc); hc_screen_defaults(); }

/* 設定頁: 進入時複製一份, 編輯的都是副本 */
static inline void hc_work_begin(void) { g_whc = g_hc; g_wsc = g_sc; }
static inline void hc_work_commit(void)
{
    heater_cfg_sanitize(&g_whc);
    hc_screen_sanitize_p(&g_wsc);
    g_hc = g_whc;
    g_sc = g_wsc;
}
static inline void hc_work_defaults(void) { heater_cfg_defaults(&g_whc); }      /* 只還原計時器 (同原版) */

static inline int hc_resolve(int f)
{
    if (f == F_PRE_CUR) return g_whc.heat_smart ? F_PRE1 : F_PRE0;
    if (f == F_IN_CUR)  return g_whc.heat_smart ? F_IN1 : F_IN0;
    return f;
}
static inline int hc_get(int f)
{
    switch (hc_resolve(f)) {
    case F_VENT: return g_whc.vent_min;      case F_VENT2: return g_whc.vent2_min;
    case F_COOL: return g_whc.cool_min;      case F_DRY: return g_whc.dry_min;
    case F_PRE0: return g_whc.heat_pre_min[0]; case F_IN0: return g_whc.heat_in_min[0];
    case F_PRE1: return g_whc.heat_pre_min[1]; case F_IN1: return g_whc.heat_in_min[1];
    case F_H24_EVERY: return g_whc.h24_every_h; case F_H24_RUN: return g_whc.h24_run_min;
    case F_FILTER: return g_whc.filter_limit_h;
    case F_STBY_S: return g_wsc.standby_s;   case F_SLEEP_S: return g_wsc.sleep_s;
    case F_BRIGHT: return g_wsc.brightness;
    }
    return 0;
}
static inline void hc_set(int f, int v)
{
    switch (hc_resolve(f)) {
    case F_VENT: g_whc.vent_min = (uint16_t)v; break;     case F_VENT2: g_whc.vent2_min = (uint16_t)v; break;
    case F_COOL: g_whc.cool_min = (uint16_t)v; break;     case F_DRY: g_whc.dry_min = (uint16_t)v; break;
    case F_PRE0: g_whc.heat_pre_min[0] = (uint16_t)v; break; case F_IN0: g_whc.heat_in_min[0] = (uint16_t)v; break;
    case F_PRE1: g_whc.heat_pre_min[1] = (uint16_t)v; break; case F_IN1: g_whc.heat_in_min[1] = (uint16_t)v; break;
    case F_H24_EVERY: g_whc.h24_every_h = (uint16_t)v; break; case F_H24_RUN: g_whc.h24_run_min = (uint16_t)v; break;
    case F_FILTER: g_whc.filter_limit_h = (uint16_t)v; break;
    case F_STBY_S: g_wsc.standby_s = (uint16_t)v; break;  case F_SLEEP_S: g_wsc.sleep_s = (uint16_t)v; break;
    case F_BRIGHT: g_wsc.brightness = (uint8_t)v; break;
    }
}
/* 範圍 / 每次加減量 (同原版設定頁) */
static inline void hc_limits(int f, int *mn, int *mx, int *st)
{
    *mn = HEATER_MIN_MIN; *st = HEATER_STEP_MIN;
    switch (hc_resolve(f)) {
    case F_VENT: case F_VENT2: *mx = HEATER_MAX_MIN_VENT; break;
    case F_COOL: *mx = HEATER_MAX_MIN_COOL; break;
    case F_DRY:  *mx = HEATER_MAX_MIN_DRY; break;
    case F_PRE0: case F_IN0: case F_PRE1: case F_IN1: *mx = HEATER_MAX_MIN_HEAT - HEATER_MIN_MIN; break;
    case F_H24_EVERY: *mn = 1; *mx = 24; *st = 1; break;
    case F_H24_RUN: *mx = 720; break;
    case F_FILTER: *mn = 10; *mx = 9990; *st = 10; break;
    case F_STBY_S: *mn = 10; *mx = 1800; *st = 10; break;
    case F_SLEEP_S: *mn = 10; *mx = 3600; *st = 10; break;
    case F_BRIGHT: *mn = 10; *mx = 100; *st = 5; break;
    default: *mx = 720; break;
    }
}
static inline void hc_step(int f, int dir)
{
    if (hc_resolve(f) == F_H24_EVERY) {              /* 24HR 智能「每 N 小時」: 只能 1 2 3 4 6 8 12 (24 / N 次) */
        static const int ok[] = {1, 2, 3, 4, 6, 8, 12};
        int idx = 0;
        for (int i = 0; i < 7; i++) if (ok[i] <= hc_get(f)) idx = i;
        idx = hc_clampi(idx + dir, 0, 6);
        hc_set(f, ok[idx]);
        heater_cfg_sanitize(&g_whc);                 /* 每次運行分鐘數不得超過週期 */
        return;
    }
    int mn, mx, st;
    hc_limits(f, &mn, &mx, &st);
    hc_set(f, hc_clampi(hc_get(f) + dir * st, mn, mx));
    heater_cfg_sanitize(&g_whc);                 /* 例如暖房合計不得超過 3 小時 */
    hc_screen_sanitize_p(&g_wsc);
}
static inline void hc_toggle(int t)
{
    switch (t) {
    case T_HEAT_SMART: g_whc.heat_smart = !g_whc.heat_smart; break;
    case T_H24_SMART:  g_whc.h24_smart = !g_whc.h24_smart; break;
    case T_STBY_ON:    g_wsc.standby_on = !g_wsc.standby_on; break;
    case T_SLEEP_ON:   g_wsc.sleep_on = !g_wsc.sleep_on; break;
    }
    heater_cfg_sanitize(&g_whc);
}
static inline bool hc_toggle_get(int t)
{
    switch (t) {
    case T_HEAT_SMART: return g_whc.heat_smart;
    case T_H24_SMART:  return g_whc.h24_smart;
    case T_STBY_ON:    return g_wsc.standby_on;
    default:           return g_wsc.sleep_on;
    }
}

/* 設定存放: 一個 int 陣列 (ESPHome globals, restore_value), 第 0 格為魔術數字 */
#define HC_STORE_N 24
static inline void hc_store_save(int *s)
{
    int i = 0;
    s[i++] = HC_MAGIC;
    s[i++] = g_hc.vent_min;  s[i++] = g_hc.vent2_min; s[i++] = g_hc.cool_min;  s[i++] = g_hc.dry_min;
    s[i++] = g_hc.heat_pre_min[0]; s[i++] = g_hc.heat_in_min[0]; s[i++] = g_hc.heat_pre_min[1]; s[i++] = g_hc.heat_in_min[1];
    s[i++] = g_hc.heat_smart; s[i++] = g_hc.h24_every_h; s[i++] = g_hc.h24_run_min; s[i++] = g_hc.h24_smart;
    s[i++] = g_hc.filter_limit_h;
    s[i++] = g_sc.brightness; s[i++] = g_sc.standby_on; s[i++] = g_sc.standby_s; s[i++] = g_sc.sleep_on; s[i++] = g_sc.sleep_s;
}
static inline bool hc_store_load(const int *s)
{
    hc_defaults_all();
    if (s[0] != HC_MAGIC) return false;          /* 第一次開機 / 格式不符: 用預設值 */
    int i = 1;
    g_hc.vent_min = (uint16_t)s[i++]; g_hc.vent2_min = (uint16_t)s[i++]; g_hc.cool_min = (uint16_t)s[i++]; g_hc.dry_min = (uint16_t)s[i++];
    g_hc.heat_pre_min[0] = (uint16_t)s[i++]; g_hc.heat_in_min[0] = (uint16_t)s[i++];
    g_hc.heat_pre_min[1] = (uint16_t)s[i++]; g_hc.heat_in_min[1] = (uint16_t)s[i++];
    g_hc.heat_smart = s[i++] != 0; g_hc.h24_every_h = (uint16_t)s[i++]; g_hc.h24_run_min = (uint16_t)s[i++]; g_hc.h24_smart = s[i++] != 0;
    g_hc.filter_limit_h = (uint16_t)s[i++];
    g_sc.brightness = (uint8_t)s[i++]; g_sc.standby_on = s[i++] != 0; g_sc.standby_s = (uint16_t)s[i++];
    g_sc.sleep_on = s[i++] != 0; g_sc.sleep_s = (uint16_t)s[i++];
    heater_cfg_sanitize(&g_hc);
    hc_screen_sanitize();
    return true;
}

/* 運轉時間 (總計 / 濾網); 每 600 秒或運轉剛停止時才要求寫入 flash */
static uint32_t g_run_total = 0, g_run_filter = 0, g_run_unsaved = 0;
static bool g_run_was = false;
static inline bool hc_runtime_tick(bool running)
{
    bool save = false;
    if (running) {
        g_run_total++; g_run_filter++; g_run_unsaved++;
        if (g_run_unsaved >= 600) save = true;
    } else if (g_run_was && g_run_unsaved > 0) {
        save = true;
    }
    g_run_was = running;
    if (save) g_run_unsaved = 0;
    return save;
}
static inline bool hc_filter_due(void) { return g_hc.filter_limit_h > 0 && g_run_filter >= (uint32_t)g_hc.filter_limit_h * 3600u; }
static inline std::string hc_runtime_text(uint32_t s)
{
    char b[40];
    const uint32_t d = s / 86400u, h = (s % 86400u) / 3600u, m = (s % 3600u) / 60u;
    if (d > 0) snprintf(b, sizeof b, "%u 天 %u 小時", (unsigned)d, (unsigned)h);
    else       snprintf(b, sizeof b, "%u 小時 %u 分", (unsigned)h, (unsigned)m);
    return b;
}

/* 休眠 / 待機判斷 (idle_ms = LVGL 距離上次觸碰的毫秒數): 待機頁面運轉中也可進入; 休眠只在「沒有任何功能運轉」時 */
static inline bool hc_should_sleep(uint32_t idle_ms)
{ return g_sc.sleep_on && g_hs.mode == HEATER_MODE_NONE && idle_ms >= (uint32_t)g_sc.sleep_s * 1000u; }
static inline bool hc_should_standby(uint32_t idle_ms)      /* 運轉中也可以進入待機頁面 (但不會休眠) */
{ return g_sc.standby_on && idle_ms >= (uint32_t)g_sc.standby_s * 1000u; }

/* 天氣 (Open-Meteo, WMO 代碼): 成功取得才更新; 失敗或尚未收到新資訊時一直維持上一次的資料 (不會因過期清空)。
 * 15 分鐘更新一次, 上次嘗試失敗則 30 秒後重試。 */
static float g_wx_t = 0, g_wx_h = 0;
static int g_wx_code = 0;
static uint32_t g_wx_last_try = 0;
static bool g_wx_valid = false, g_wx_tried = false, g_wx_last_ok = false;
static inline bool hc_wx_due(uint32_t now)
{ return !g_wx_tried || (now - g_wx_last_try) >= (g_wx_last_ok ? 15u * 60u * 1000u : 30u * 1000u); }
static inline void hc_wx_attempt(uint32_t now) { g_wx_tried = true; g_wx_last_try = now; g_wx_last_ok = false; }
static inline void hc_wx_set(float t, float h, int code, uint32_t now)
{ (void)now; g_wx_t = t; g_wx_h = h; g_wx_code = code; g_wx_valid = true; g_wx_last_ok = true; }
static inline bool hc_wx_get(uint32_t now, float *t, float *h, int *code)
{ (void)now; *t = g_wx_t; *h = g_wx_h; *code = g_wx_code; return g_wx_valid; }
static inline const char *hc_weather_text(int code)
{
    switch (code) {
    case 0:  return "晴";
    case 1:  return "大致晴朗";
    case 2:  return "多雲";
    case 3:  return "陰天";
    case 45: case 48: return "起霧";
    case 51: case 53: case 55: return "毛毛雨";
    case 56: case 57: return "凍毛毛雨";
    case 61: return "小雨";
    case 63: return "中雨";
    case 65: return "大雨";
    case 66: case 67: return "凍雨";
    case 71: return "小雪";
    case 73: return "中雪";
    case 75: return "大雪";
    case 77: return "雪粒";
    case 80: case 81: case 82: return "陣雨";
    case 85: case 86: return "陣雪";
    case 95: return "雷雨";
    case 96: case 99: return "雷雨冰雹";
    default: return "--";
    }
}
/* 圖示索引: 0 sun, 1 partly, 2 rain, 3 wind, 4 thunder, 5 night, 6 cloud (同 panel_utils.c) */
static inline int hc_weather_icon(int code, int hour)
{
    const bool night = (hour < 6 || hour >= 18);
    switch (code) {
    case 0:  return night ? 5 : 0;
    case 1: case 2: return night ? 5 : 1;
    case 3:  return 6;
    case 45: case 48: return 3;
    case 51: case 53: case 55: case 56: case 57:
    case 61: case 63: case 65: case 66: case 67:
    case 71: case 73: case 75: case 77:
    case 80: case 81: case 82: case 85: case 86: return 2;
    case 95: case 96: case 99: return 4;
    default: return 6;
    }
}
static inline std::string hc_clock_text(bool synced, int hour, int minute)
{
    char b[16];
    if (!synced) return "--:--";
    snprintf(b, sizeof b, "%02d:%02d", hour, minute);
    return b;
}
/* wday: 0 = 週日 */
static inline std::string hc_date_text(bool synced, int year, int month, int day, int wday)
{
    static const char *const wd[7] = {"日", "一", "二", "三", "四", "五", "六"};
    char b[48];
    if (!synced) return "----";
    snprintf(b, sizeof b, "%04d年%02d月%02d日 週%s", year, month, day, wd[(wday >= 0 && wday < 7) ? wday : 0]);
    return b;
}

/* Home Assistant 下拉選單 (功能): 停止 / 換氣 / 換氣強 / 沐浴前 / 沐浴中 / 乾燥 / 涼風 / 24HR */
static inline const char *hc_select_text(const heater_state_t *s)
{
    switch (s->mode) {
    case HEATER_MODE_VENT: return s->sub == HEATER_SUB_VENT_STRONG ? "換氣強" : "換氣";
    case HEATER_MODE_HEAT: return s->sub == HEATER_SUB_HEAT_IN ? "沐浴中" : "沐浴前";
    case HEATER_MODE_COOL: return "涼風";
    case HEATER_MODE_DRY:  return "乾燥";
    case HEATER_MODE_24HR: return "24HR";
    default:               return "停止";
    }
}
static inline bool hc_remote_select(const std::string &opt, bool allow_heat)
{
    if (opt == "停止")   return g_hs.mode != HEATER_MODE_NONE ? hc_panel_stop() : false;   /* 遵守冷卻規則 */
    if (opt == "換氣")   return hc_remote_sub(HEATER_MODE_VENT, HEATER_SUB_VENT_NORMAL, true);
    if (opt == "換氣強") return hc_remote_sub(HEATER_MODE_VENT, HEATER_SUB_VENT_STRONG, true);
    if (opt == "沐浴前") return hc_remote_sub(HEATER_MODE_HEAT, HEATER_SUB_HEAT_PRE, allow_heat);   /* 智能開啟時永遠先沐浴前 */
    if (opt == "沐浴中") return hc_remote_sub(HEATER_MODE_HEAT, HEATER_SUB_HEAT_IN, allow_heat);
    if (opt == "乾燥")   return hc_remote_mode(HEATER_MODE_DRY, allow_heat);
    if (opt == "涼風")   return hc_remote_mode(HEATER_MODE_COOL, true);
    if (opt == "24HR")   return hc_remote_mode(HEATER_MODE_24HR, true);
    return false;
}

static inline bool hc_wait24(const heater_state_t *s) { return s->mode == HEATER_MODE_24HR && s->smart && s->sub == HEATER_SUB_24_WAIT; }

/* ================= 匯流排輸出: 面板狀態 -> 主機畫面 (gh566_out.h) =================
 * 熱源 (乾燥 / 暖房) 冷卻中 (最後 30 秒、按停止後的強制冷卻、冷卻鎖) = 送停止碼 + 散熱運轉, 由主機自己散熱 (約 29 秒);
 * 24HR = 強換氣畫面 (匯流排上相同), 智能等待時不送運轉; 其餘依模式。 */
static inline int hc_bus_target(const heater_state_t *s)
{
    using namespace gh566_out;
    switch (s->mode) {
    case HEATER_MODE_VENT: return s->sub == HEATER_SUB_VENT_STRONG ? T_STRONG : T_WEAK;
    case HEATER_MODE_COOL: return T_COOL;
    case HEATER_MODE_DRY:  return heater_logic_cooling(s) ? T_COOLDOWN : T_DRY;
    case HEATER_MODE_HEAT: return heater_logic_cooling(s) ? T_COOLDOWN : (s->sub == HEATER_SUB_HEAT_IN ? T_BATH : T_HEAT);
    case HEATER_MODE_24HR: return (s->smart && s->sub == HEATER_SUB_24_WAIT) ? T_NONE : T_STRONG;
    default:               return T_NONE;
    }
}
#ifndef GH566_OUT_HOST_TEST
static inline void hc_bus_update(void)
{
    gh566_out::set_target((uint8_t)hc_bus_target(&g_hs));
    gh566_out::set_light(g_hs.light);
}
#endif

/* ================= 運轉中禁止韌體更新 =================
 * 運轉中 (含 24HR 智能等待) 或匯流排上主機不在待機 (停止 / 散熱中) 時, 輪替 OTA 密碼, 更新端會驗證失敗被拒絕;
 * 回到停止且主機待機後還原真正的密碼。 */
static inline bool hc_ota_blocked(bool bus_busy) { return g_hs.mode != HEATER_MODE_NONE || bus_busy; }
#ifndef GH566_OUT_HOST_TEST
#include "esp_random.h"
static inline const std::string &hc_ota_lock_password(void)
{
    static std::string pw;
    if (pw.empty()) {
        char b[48];
        snprintf(b, sizeof b, "locked-%08x%08x", (unsigned)esp_random(), (unsigned)esp_random());
        pw = b;
    }
    return pw;
}
#endif
