#include "heater_logic.h"

/*
 * 各功能驅動哪些輸出通道。請依實際接線修改這兩個表。
 * 預設: 只有一路繼電器 (GPIO40), 任何模式 (含 24HR 運行中) 運轉時吸合, 停止 / 全部 OFF 時釋放;
 *       燈光尚未接線 (0)。
 */
static const uint8_t k_mode_outputs[HEATER_MODE_COUNT] = {
    [HEATER_MODE_VENT] = HEATER_OUT_RELAY0,
    [HEATER_MODE_HEAT] = HEATER_OUT_RELAY0,
    [HEATER_MODE_COOL] = HEATER_OUT_RELAY0,
    [HEATER_MODE_DRY]  = HEATER_OUT_RELAY0,
    [HEATER_MODE_24HR] = HEATER_OUT_RELAY0,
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
void heater_cfg_defaults(heater_cfg_t *c)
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

void heater_cfg_sanitize(heater_cfg_t *c)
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

uint32_t heater_logic_default_seconds(const heater_cfg_t *cfg, heater_mode_t m, uint8_t sub)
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
void heater_logic_init(heater_state_t *s)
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

bool heater_logic_tap_mode(heater_state_t *s, const heater_cfg_t *cfg, heater_mode_t m)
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

bool heater_logic_tap_light(heater_state_t *s)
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

bool heater_logic_cooling(const heater_state_t *s)
{
    return natural_cooling(s) || (s && s->mode != HEATER_MODE_NONE && s->lock_s > 0);
}

uint32_t heater_logic_cooling_seconds(const heater_state_t *s)
{
    if (!heater_logic_cooling(s)) return 0;
    const uint32_t a = natural_cooling(s) ? s->remain_s : 0;
    return a > s->lock_s ? a : s->lock_s;
}

bool heater_logic_tap_stop(heater_state_t *s)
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

bool heater_logic_adjust_time(heater_state_t *s, int steps)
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

bool heater_logic_tick(heater_state_t *s, const heater_cfg_t *cfg, uint32_t seconds)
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

bool heater_logic_standby_label(const heater_state_t *s)
{
    return s && s->mode == HEATER_MODE_NONE && s->idle_s >= HEATER_STANDBY_LABEL_S;
}

bool heater_logic_ion_visible(const heater_state_t *s)
{
    return s && (s->mode == HEATER_MODE_COOL || s->mode == HEATER_MODE_DRY);
}

bool heater_logic_running(const heater_state_t *s)
{
    return s && s->mode != HEATER_MODE_NONE && !(s->mode == HEATER_MODE_24HR && s->sub == HEATER_SUB_24_WAIT);
}

uint8_t heater_logic_output_mask(const heater_state_t *s)
{
    if (!s) return 0;
    uint8_t mask = 0;
    if (heater_logic_running(s)) mask |= k_mode_outputs[s->mode];
    if (s->light) mask |= k_light_outputs;
    return mask;
}

const char *heater_mode_name(heater_mode_t m)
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
