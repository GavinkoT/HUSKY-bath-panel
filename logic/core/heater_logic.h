#pragma once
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

void heater_cfg_defaults(heater_cfg_t *c);
void heater_cfg_sanitize(heater_cfg_t *c);          /* 夾到合法範圍, 並確保暖房合計 <= 3 小時 */

void heater_logic_init(heater_state_t *s);

/* 以下函式回傳「狀態是否有改變」 */
bool heater_logic_tap_mode(heater_state_t *s, const heater_cfg_t *cfg, heater_mode_t m);
bool heater_logic_tap_light(heater_state_t *s);
bool heater_logic_tap_stop(heater_state_t *s);      /* 冷卻中無效; 乾燥 / 暖房運轉滿 10 秒 -> 進入強制冷卻 30 秒而非立刻停止 */
bool heater_logic_adjust_time(heater_state_t *s, int steps);   /* steps: +1 上鍵 / -1 下鍵 (冷卻中仍有效) */
bool heater_logic_tick(heater_state_t *s, const heater_cfg_t *cfg, uint32_t seconds);   /* 每秒呼叫; 階段 / 模式改變時回傳 true */

bool     heater_logic_cooling(const heater_state_t *s);
uint32_t heater_logic_cooling_seconds(const heater_state_t *s);   /* 冷卻中要顯示的秒數 (非冷卻中 = 0) */         /* 乾燥 / 暖房最後 30 秒 (含按停止後的強制冷卻) */
bool     heater_logic_standby_label(const heater_state_t *s);   /* 停止滿 300 秒 */
bool     heater_logic_ion_visible(const heater_state_t *s);
bool     heater_logic_running(const heater_state_t *s);         /* 輸出作用中 (24HR 智能等待時不算) */
uint32_t heater_logic_default_seconds(const heater_cfg_t *cfg, heater_mode_t m, uint8_t sub);

/* 依目前狀態算出要驅動的輸出通道 (對應表在 heater_logic.c 的 k_mode_outputs) */
uint8_t     heater_logic_output_mask(const heater_state_t *s);
const char *heater_mode_name(heater_mode_t m);
