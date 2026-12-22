#pragma once
// GH566 匯流排輸出 (ESP 當面板, 直接送畫面給主機)。移植自 gh566_policy.h (虛擬面板 Virtual) 與 gh566_mitm.h (SPI 輸出)。
// 只保留「輸出」: 不擷取面板、不轉發; 燈只用「切換」(燈位元常駐), 不含「單次」。
//
// 匯流排: 每 10.24 ms 一個畫面, SPI mode 0、MSB 先送、250 kHz, 兩個位元組之間間隔約 7 µs。
//   待機 / 散熱運轉 = 8 時脈 (1 個位元組), 其餘 = 16 時脈 (2 個位元組)。燈 = 最後一個位元組的 0x40。
//   強換氣與 24 小時換氣在匯流排上相同 (E1 20)。
// 腳位 (預設, 可在 YAML substitutions 修改): GPIO1 = MOSI (資料)、GPIO2 = CLK (時脈)、GPIO40 = DET (面板偵測)。
// DET 流程: 開機先拉 LOW (主機判定無面板) -> 初始化螢幕 / Wi-Fi -> 等 500 ms -> 拉 HIGH (電晶體導通, DET 被拉低 = 有面板)。
//   設備無作動 60 秒 (含 24HR 智能等待) 後放開 DET (拉 LOW) 並停止送畫面, 下次啟動才重新拉 HIGH; 運轉中不放開 (見 DetPolicy)。

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#ifndef GH566_OUT_HOST_TEST
#include "esphome/core/log.h"
#include "driver/spi_master.h"
#include "driver/gpio.h"
#include "esp_timer.h"
#include "esp_rom_sys.h"
#endif

namespace gh566_out {

struct Frame {
  bool valid = false;
  uint8_t n = 0;    // 8 或 16
  uint8_t w1 = 0;   // 第一字 (n == 8 時就是唯一的字)
  uint8_t w2 = 0;   // 第二字 (n == 16)
  bool operator==(const Frame &o) const { return valid == o.valid && n == o.n && w1 == o.w1 && (n == 8 || w2 == o.w2); }
};

// 要求的狀態 (由面板邏輯每秒更新)
enum Target : uint8_t {
  T_NONE = 0,    // 停止 / 待機
  T_WEAK,        // 換氣 (弱)
  T_STRONG,      // 換氣 (強) / 24HR 運行
  T_COOL,        // 涼風
  T_DRY,         // 乾燥
  T_HEAT,        // 暖房 沐浴前
  T_BATH,        // 暖房 沐浴中
  T_COOLDOWN,    // 熱源停止: 送停止碼 + 散熱運轉 (冷卻中)
};

static inline bool is_heat_target(uint8_t t) { return t == T_DRY || t == T_HEAT || t == T_BATH; }

enum Mode : uint8_t { M_NONE, M_STANDBY, M_AFTERRUN, M_VENT, M_COOL, M_DRY, M_HEAT_PRE, M_HEAT_MID, M_STOP, M_UNKNOWN };

static inline Mode mode_of(const Frame &f) {
  if (!f.valid) return M_NONE;
  if (f.n == 8) {
    uint8_t w = f.w1 & (uint8_t) ~0x40;
    if (w == 0) return M_STANDBY;
    if ((w & 0xF0) == 0) return M_AFTERRUN;
    return M_UNKNOWN;
  }
  switch (f.w1) {
    case 0xE1: return M_VENT;
    case 0xD2: return M_COOL;
    case 0x2D: return M_DRY;
    case 0x78: return M_HEAT_PRE;
    case 0x1E: return M_HEAT_MID;
    case 0x55: return M_STOP;
    default: return M_UNKNOWN;
  }
}
static inline bool light_of(const Frame &f) { return f.valid && ((f.n == 8 ? f.w1 : f.w2) & 0x40); }
static inline Frame with_light(Frame f, bool on) {
  uint8_t &w = (f.n == 8) ? f.w1 : f.w2;
  w = on ? (w | 0x40) : (w & (uint8_t) ~0x40);
  return f;
}
static inline std::string describe(const Frame &f) {
  if (!f.valid) return "無輸出";
  uint8_t st = (f.n == 16) ? (f.w2 & 0x30) : 0;
  switch (mode_of(f)) {
    case M_STANDBY: return "待機";
    case M_AFTERRUN: return "散熱中";
    case M_VENT: return st == 0x10 ? "換氣（弱）" : (st == 0x20 ? "換氣（啟動2／強）" : "換氣（啟動中）");
    case M_COOL: return (f.w2 & 0x0F) == 0 ? "涼風（啟動中）" : "涼風";
    case M_DRY: return "乾燥";
    case M_HEAT_PRE: return "暖房（沐浴前）";
    case M_HEAT_MID: return "暖房（沐浴中）";
    case M_STOP: return "停止";
    default: return "未知";
  }
}
static inline std::string hex_of(const Frame &f) {
  if (!f.valid) return "無";
  char b[40];
  if (f.n == 8) snprintf(b, sizeof(b), "8 時脈 %02X", f.w1);
  else snprintf(b, sizeof(b), "16 時脈 %02X %02X", f.w1, f.w2);
  return b;
}

// 虛擬面板 (同 gh566_policy.h): 啟動 299 畫面、停止 199 畫面、暖房(沐浴中) 1E+0E 400 畫面、熱源停止後散熱運轉 2644 畫面 (約 27 秒)
class Virtual {
 public:
  enum S { STANDBY, WEAK_A, WEAK_B, WEAK_RUN, STRONG_A, STRONG_RUN, COOL_A, COOL_RUN,
           DRY_A, DRY_RUN, HEAT_A, HEAT_RUN, BATH_A, BATH_B, BATH_C, BATH_RUN, STOP, AFTERRUN };
  static const int START_FRAMES = 299;
  static const int STOP_FRAMES = 199;
  static const int BATH_C_FRAMES = 400;
  static const int AFTERRUN_FRAMES = 2644;
  S s = STANDBY;
  int left = 0;
  bool light = false;
  uint8_t cool_word = 0x06;   // 熱源停止後: 停止碼的第二字與散熱運轉的字 (預設 0x06)
  uint8_t stop_w2 = 0x00;

  static bool is_run(S x) { return x != STANDBY && x != STOP && x != AFTERRUN; }
  static bool is_heat_state(S x) { return x >= DRY_A && x <= BATH_RUN; }
  bool running() const { return is_run(s); }
  bool heating() const { return is_heat_state(s); }
  bool finishing() const { return s == STOP || s == AFTERRUN; }

  void start(S ns) { s = ns; left = START_FRAMES; stop_w2 = 0; }
  void request_stop(bool heat) { stop_w2 = heat ? cool_word : 0; s = STOP; left = STOP_FRAMES; }

  Frame next() {
    Frame f;
    f.valid = true;
    f.n = 16;
    switch (s) {
      case STANDBY: f.n = 8; f.w1 = 0; break;
      case WEAK_A: f.w1 = 0xE1; f.w2 = 0x00; if (--left <= 0) { left = START_FRAMES; s = WEAK_B; } break;
      case WEAK_B: f.w1 = 0xE1; f.w2 = 0x20; if (--left <= 0) s = WEAK_RUN; break;
      case WEAK_RUN: f.w1 = 0xE1; f.w2 = 0x10; break;
      case STRONG_A: f.w1 = 0xE1; f.w2 = 0x00; if (--left <= 0) s = STRONG_RUN; break;
      case STRONG_RUN: f.w1 = 0xE1; f.w2 = 0x20; break;
      case COOL_A: f.w1 = 0xD2; f.w2 = 0x00; if (--left <= 0) s = COOL_RUN; break;
      case COOL_RUN: f.w1 = 0xD2; f.w2 = 0x05; break;
      case DRY_A: f.w1 = 0x2D; f.w2 = 0x00; if (--left <= 0) s = DRY_RUN; break;
      case DRY_RUN: f.w1 = 0x2D; f.w2 = 0x0D; break;
      case HEAT_A: f.w1 = 0x78; f.w2 = 0x00; if (--left <= 0) s = HEAT_RUN; break;
      case HEAT_RUN: f.w1 = 0x78; f.w2 = 0x0D; break;
      case BATH_A: f.w1 = 0x1E; f.w2 = 0x00; if (--left <= 0) { left = START_FRAMES; s = BATH_B; } break;
      case BATH_B: f.w1 = 0x1E; f.w2 = 0x0D; if (--left <= 0) { left = BATH_C_FRAMES; s = BATH_C; } break;
      case BATH_C: f.w1 = 0x1E; f.w2 = 0x0E; if (--left <= 0) s = BATH_RUN; break;
      case BATH_RUN: f.w1 = 0x1E; f.w2 = 0x8E; break;
      case STOP:
        f.w1 = 0x55; f.w2 = stop_w2;
        if (--left <= 0) { if (stop_w2) { s = AFTERRUN; left = AFTERRUN_FRAMES; } else s = STANDBY; }
        break;
      case AFTERRUN:
        f.n = 8; f.w1 = stop_w2;
        if (--left <= 0) s = STANDBY;
        break;
    }
    return with_light(f, light);
  }
};

// 序列器: 把「要求的狀態」(Target) 轉成合法的畫面序列。
//  * 熱源之間 (沐浴前 / 沐浴中 / 乾燥) 直接切換, 不冷卻 (direct_heat_switch = true, 預設)。
//  * 熱源切到換氣 / 涼風 / 24HR: 先送停止碼 + 散熱運轉 (冷卻, 約 29 秒), 回到待機後才啟動新功能。
//  * 換氣 <-> 涼風直接切換; 換氣 / 涼風 -> 熱源: 先停止回到待機 (約 2 秒) 再啟動 (熱源只從待機啟動)。
//  * 停止 / 散熱 (STOP、AFTERRUN) 期間要求新的運轉: 等回到待機才啟動 (不中斷主機的散熱)。
class Sequencer {
 public:
  bool direct_heat_switch = true;
  Virtual v;
  void set_cool_word(uint8_t w) { v.cool_word = w; }
  void set_light(bool on) { v.light = on; }

  void set_target(uint8_t t) {
    if (t == target_) return;
    target_ = t;
    apply(t);
  }
  uint8_t target() const { return target_; }
  uint8_t pending() const { return pending_; }

  Frame next() {
    if (pending_ != T_NONE && v.s == Virtual::STANDBY) {            // 回到待機: 啟動等待中的運轉
      uint8_t p = pending_;
      pending_ = T_NONE;
      begin(p);
    }
    return last_ = v.next();
  }
  Frame last() const { return last_; }
  bool busy() const { return v.s != Virtual::STANDBY; }            // 主機不在待機 (運轉 / 停止 / 散熱中)

 private:
  uint8_t target_ = T_NONE, pending_ = T_NONE;
  Frame last_;

  static Virtual::S start_state(uint8_t t) {
    switch (t) {
      case T_WEAK: return Virtual::WEAK_A;
      case T_STRONG: return Virtual::STRONG_A;
      case T_COOL: return Virtual::COOL_A;
      case T_DRY: return Virtual::DRY_A;
      case T_HEAT: return Virtual::HEAT_A;
      default: return Virtual::BATH_A;
    }
  }
  void begin(uint8_t t) { v.start(start_state(t)); }
  void apply(uint8_t t) {
    if (t == T_NONE) {
      pending_ = T_NONE;
      if (v.running()) v.request_stop(v.heating());
      return;
    }
    if (t == T_COOLDOWN) {                       // 熱源停止 (冷卻中)
      pending_ = T_NONE;
      if (v.heating()) v.request_stop(true);
      return;
    }
    // 啟動 / 切換運轉
    if (v.s == Virtual::STANDBY) { pending_ = T_NONE; begin(t); return; }
    if (v.finishing()) { pending_ = t; return; }                       // 停止 / 散熱中: 等回到待機
    if (is_heat_target(t)) {
      if (v.heating() && direct_heat_switch) { pending_ = T_NONE; begin(t); return; }   // 熱源 -> 熱源: 直接切換, 不冷卻
      pending_ = t;                                                                      // 其他 -> 熱源: 先停止回到待機再啟動
      v.request_stop(v.heating());
      return;
    }
    if (v.heating()) {                                                 // 熱源 -> 換氣 / 涼風 / 24HR: 先冷卻再執行
      pending_ = t;
      v.request_stop(true);
      return;
    }
    pending_ = T_NONE;                                                 // 換氣 <-> 涼風: 直接切換
    begin(t);
  }
};

// DET (面板偵測腳) 策略: 設備無作動 (沒有功能運轉、燈不亮、主機已回到待機; 24HR 智能等待也算) 滿 release_frames 個畫面 (預設 60 秒)
// 就「放開」DET (拉 LOW, 主機判定沒有面板, 同時停止送畫面); 直到下一次需要 (啟動功能 / 燈) 才重新拉 HIGH,
// 並等 settle_frames 個畫面 (預設約 0.5 秒) 讓主機偵測到面板後才開始送啟動序列。運轉中 (含停止後的散熱) 不放開。
class DetPolicy {
 public:
  uint32_t release_frames = 5860;   // 60 秒 / 10.24 ms
  uint32_t settle_frames = 49;      // 約 0.5 秒
  bool asserted = true;             // 目前是否「有面板」(GPIO HIGH)
  void tick(bool demand) {
    if (demand) {
      idle_ = 0;
      if (!asserted) { asserted = true; settle_ = settle_frames; }
    } else if (asserted && settle_ == 0) {
      if (++idle_ >= release_frames) { asserted = false; idle_ = 0; }
    }
    if (settle_ > 0) settle_--;
  }
  bool target_allowed() const { return asserted && settle_ == 0; }   // 剛重新拉 HIGH 的 0.5 秒內先不開始運轉
  void set_release_seconds(uint32_t sec) { release_frames = (uint32_t) ((uint64_t) sec * 1000000ULL / 10240ULL); if (release_frames == 0) release_frames = 1; }
 private:
  uint32_t idle_ = 0, settle_ = 0;
};

#ifndef GH566_OUT_HOST_TEST
// ======================= 硬體部分 (ESP32) =======================
static const char *const TAG = "gh566_out";
static const uint64_t FRAME_US = 10240;

static Sequencer seq;
static DetPolicy det;
static volatile bool det_level = false;
static spi_device_handle_t dev = nullptr;
static esp_timer_handle_t timer = nullptr;
static gpio_num_t pin_det = GPIO_NUM_NC;
static volatile bool enabled = false;
static volatile int byte_gap_us = 7;
static volatile uint8_t req_target = T_NONE;
static volatile bool req_light = false;
static volatile uint8_t s_valid = 0, s_n = 0, s_w1 = 0, s_w2 = 0;
static volatile bool s_busy = false;
static volatile bool s_det = false;
static volatile uint32_t s_sent = 0;

static void send_frame(const Frame &f) {
  if (dev == nullptr) return;
  spi_transaction_t t;
  memset(&t, 0, sizeof(t));
  t.flags = SPI_TRANS_USE_TXDATA;
  t.length = 8;
  t.tx_data[0] = f.w1;
  spi_device_acquire_bus(dev, portMAX_DELAY);
  spi_device_polling_transmit(dev, &t);
  if (f.n == 16) {
    esp_rom_delay_us(byte_gap_us);
    memset(&t, 0, sizeof(t));
    t.flags = SPI_TRANS_USE_TXDATA;
    t.length = 8;
    t.tx_data[0] = f.w2;
    spi_device_polling_transmit(dev, &t);
  }
  spi_device_release_bus(dev);
}

static void on_timer(void *arg) {
  (void) arg;
  const uint8_t tgt = req_target;
  const bool lt = req_light;
  const bool demand = (tgt != T_NONE) || lt || seq.busy();
  det.tick(demand);
  if (det.asserted != det_level) {                   // 放開 / 重新拉起 DET
    det_level = det.asserted;
    gpio_set_level(pin_det, det_level ? 1 : 0);
    ESP_LOGW(TAG, "DET (GPIO%d) %s", (int) pin_det, det_level ? "拉 HIGH: 面板啟用" : "放開: 設備無作動, 直到下次啟動");
  }
  seq.set_light(lt);
  seq.set_target(det.target_allowed() ? tgt : (uint8_t) T_NONE);
  Frame f = seq.next();
  if (enabled && det.asserted) { send_frame(f); s_sent = s_sent + 1; }
  static Frame prev;
  if (det.asserted && !(f == prev) && (mode_of(f) != mode_of(prev) || light_of(f) != light_of(prev) || f.n != prev.n || ((f.n == 16) && ((f.w2 & 0x3F) != (prev.w2 & 0x3F))))) {
    ESP_LOGI(TAG, "輸出：%s，燈%s (%s)", describe(f).c_str(), light_of(f) ? "亮" : "滅", hex_of(f).c_str());
  }
  prev = f;
  s_busy = seq.busy();
  s_det = det.asserted;
  s_valid = f.valid; s_n = f.n; s_w1 = f.w1; s_w2 = f.w2;
}

// 步驟 1 (開機最早): DET 拉 LOW = 主機判定「沒有面板」
static void early_init(int det_pin_no) {
  pin_det = (gpio_num_t) det_pin_no;
  gpio_config_t io = {};
  io.pin_bit_mask = 1ULL << det_pin_no;
  io.mode = GPIO_MODE_OUTPUT;
  io.pull_up_en = GPIO_PULLUP_DISABLE;
  io.pull_down_en = GPIO_PULLDOWN_DISABLE;
  io.intr_type = GPIO_INTR_DISABLE;
  gpio_config(&io);
  gpio_set_level(pin_det, 0);
}

// 步驟 2 (螢幕 / Wi-Fi 初始化完成、再等 500 ms 之後): 啟動 SPI 與計時器, DET 拉 HIGH (電晶體導通, DET 被拉低 = 有面板)
static void start(int mosi, int clk, int det_pin, bool enable_output, int cool_word, bool direct_heat, int release_after_s) {
  seq.direct_heat_switch = direct_heat;
  seq.set_cool_word((uint8_t) (cool_word & 0x3F));
  det.set_release_seconds((uint32_t) (release_after_s > 0 ? release_after_s : 60));
  if (pin_det == GPIO_NUM_NC) early_init(det_pin);
  if (!enable_output) {
    ESP_LOGW(TAG, "匯流排輸出未啟用 (substitutions: bus_output = \"false\"): DET 保持 LOW、不送任何畫面");
    return;
  }
  spi_bus_config_t bus = {};
  bus.mosi_io_num = mosi;
  bus.miso_io_num = -1;
  bus.sclk_io_num = clk;
  bus.quadwp_io_num = -1;
  bus.quadhd_io_num = -1;
  bus.max_transfer_sz = 4;
  // 螢幕初始化可能已占用其中一個 SPI 主機, 依序嘗試
  spi_host_device_t host = SPI3_HOST;
  esp_err_t e = spi_bus_initialize(host, &bus, SPI_DMA_DISABLED);
  if (e != ESP_OK) { host = SPI2_HOST; e = spi_bus_initialize(host, &bus, SPI_DMA_DISABLED); }
  if (e != ESP_OK) { ESP_LOGE(TAG, "spi_bus_initialize 失敗: %d (DET 保持 LOW)", (int) e); return; }
  spi_device_interface_config_t cfg = {};
  cfg.clock_speed_hz = 250000;
  cfg.mode = 0;
  cfg.spics_io_num = -1;
  cfg.queue_size = 1;
  e = spi_bus_add_device(host, &cfg, &dev);
  if (e != ESP_OK) { ESP_LOGE(TAG, "spi_bus_add_device 失敗: %d (DET 保持 LOW)", (int) e); return; }
  esp_timer_create_args_t args = {};
  args.callback = on_timer;
  args.name = "gh566_out";
  e = esp_timer_create(&args, &timer);
  if (e != ESP_OK) { ESP_LOGE(TAG, "esp_timer_create 失敗: %d (DET 保持 LOW)", (int) e); return; }
  enabled = true;
  esp_timer_start_periodic(timer, FRAME_US);
  det.asserted = true;
  det_level = true;
  gpio_set_level(pin_det, 1);                      // DET: 有面板
  ESP_LOGW(TAG, "匯流排輸出啟用: MOSI=GPIO%d CLK=GPIO%d DET=GPIO%d (SPI%d), 無作動 %d 秒後放開 DET", mosi, clk, det_pin, host == SPI2_HOST ? 2 : 3, release_after_s);
}

// ---- 給面板邏輯呼叫 ----
static void set_target(uint8_t t) { req_target = t; }
static void set_light(bool on) { req_light = on; }
static bool is_enabled() { return enabled; }
// 匯流排上主機不在待機 (含停止 / 散熱中): 此時不應重新啟動或更新韌體
static bool is_busy() { return enabled && s_busy; }
static bool det_asserted() { return s_det; }
static Frame snap() { Frame f; f.valid = s_valid; f.n = s_n; f.w1 = s_w1; f.w2 = s_w2; return f; }
static std::string out_text() { return !enabled ? std::string("未啟用") : (s_det ? describe(snap()) : std::string("DET 已放開（設備無作動）")); }
static std::string out_hex_text() { return (enabled && s_det) ? hex_of(snap()) : std::string("—"); }
#endif  // GH566_OUT_HOST_TEST

}  // namespace gh566_out
