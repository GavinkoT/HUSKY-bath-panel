#pragma once
// 螢幕擷取: 在面板上開一個小網頁伺服器 (連接埠預設 8080, 帶 HTTP 基本認證), 用瀏覽器看目前螢幕。
//   http://<設備名稱>.local:8080/               預覽頁 (按鈕重新擷取、可選每 5 秒自動更新)
//   http://<設備名稱>.local:8080/screenshot.bmp  目前螢幕的 BMP 圖片 (RGB565, 480x480)
// 使用 ESP-IDF 的 esp_http_server (獨立於 ESPHome 的網頁伺服器) 與 LVGL 的 lv_snapshot_take()。
// 擷取必須在 ESPHome 主迴圈執行 (LVGL 只能在那裡操作): 網頁處理程式送出請求, screenshot::poll() (每 100 ms) 在主迴圈擷取並通知。
// 需要 LVGL 開啟 LV_USE_SNAPSHOT (套件用 CONFIG_LV_USE_SNAPSHOT 要求); 未開啟時網頁會顯示說明, 不影響其他功能。

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

namespace screenshot {

// ------------------------------------------------------------------ 純函式 (電腦端可測試)
static inline std::string base64(const std::string &in)
{
    static const char *T = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    size_t i = 0;
    for (; i + 2 < in.size(); i += 3) {
        const uint32_t v = ((uint8_t) in[i] << 16) | ((uint8_t) in[i + 1] << 8) | (uint8_t) in[i + 2];
        out += T[v >> 18]; out += T[(v >> 12) & 63]; out += T[(v >> 6) & 63]; out += T[v & 63];
    }
    if (i + 1 == in.size()) {
        const uint32_t v = (uint8_t) in[i] << 16;
        out += T[v >> 18]; out += T[(v >> 12) & 63]; out += "==";
    } else if (i + 2 == in.size()) {
        const uint32_t v = ((uint8_t) in[i] << 16) | ((uint8_t) in[i + 1] << 8);
        out += T[v >> 18]; out += T[(v >> 12) & 63]; out += T[(v >> 6) & 63]; out += '=';
    }
    return out;
}
static inline std::string basic_token(const std::string &user, const std::string &pass) { return "Basic " + base64(user + ":" + pass); }

static inline bool secure_equal(const std::string &a, const std::string &b)   // 固定時間比較
{
    if (a.size() != b.size()) return false;
    uint8_t d = 0;
    for (size_t i = 0; i < a.size(); i++) d |= (uint8_t) (a[i] ^ b[i]);
    return d == 0;
}

/* 66 位元組 BMP 檔頭: 檔案檔頭 14 + BITMAPINFOHEADER 40 + RGB565 位元遮罩 12 (BI_BITFIELDS); 高度為負 = 由上往下存放 */
static const size_t BMP_HEADER_BYTES = 66;
static inline void put16(uint8_t *p, uint16_t v) { p[0] = v & 0xFF; p[1] = v >> 8; }
static inline void put32(uint8_t *p, uint32_t v) { p[0] = v & 0xFF; p[1] = (v >> 8) & 0xFF; p[2] = (v >> 16) & 0xFF; p[3] = v >> 24; }
static inline void bmp_header(uint8_t *h, uint32_t w, uint32_t hgt)
{
    memset(h, 0, BMP_HEADER_BYTES);
    const uint32_t data = w * hgt * 2;
    h[0] = 'B'; h[1] = 'M';
    put32(h + 2, (uint32_t) BMP_HEADER_BYTES + data);
    put32(h + 10, (uint32_t) BMP_HEADER_BYTES);
    put32(h + 14, 40);
    put32(h + 18, w);
    put32(h + 22, (uint32_t) (-(int32_t) hgt));
    put16(h + 26, 1);
    put16(h + 28, 16);
    put32(h + 30, 3);                      // BI_BITFIELDS
    put32(h + 34, data);
    put32(h + 38, 2836); put32(h + 42, 2836);
    put32(h + 54, 0xF800); put32(h + 58, 0x07E0); put32(h + 62, 0x001F);
}

static const char *INDEX_HTML =
    "<!doctype html><meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'>"
    "<title>HUSKY-bath-panel</title><body style='background:#111;color:#eee;font-family:sans-serif;text-align:center'>"
    "<h3>HUSKY-bath-panel 螢幕</h3><img id=i src='screenshot.bmp' style='max-width:100%;border:1px solid #444'>"
    "<p><button onclick='r()'>重新擷取</button> <label><input type=checkbox id=a onchange='t()'> 每 5 秒自動更新</label></p>"
    "<script>function r(){i.src='screenshot.bmp?'+Date.now()}var h;function t(){clearInterval(h);if(a.checked)h=setInterval(r,5000)}</script>";

}  // namespace screenshot

// ====================================================================== 裝置部分 (ESP32)
#if defined(USE_LVGL) && !defined(SCREENSHOT_HOST_TEST)
#include "esphome/components/lvgl/lvgl_proxy.h"
#include "esphome/core/log.h"
#include <atomic>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#if __has_include("esp_http_server.h")
#include "esp_http_server.h"
#define SCREENSHOT_HAVE_HTTPD 1
#endif

namespace screenshot {

static const char *const TAG = "screenshot";

#if defined(LV_USE_SNAPSHOT) && LV_USE_SNAPSHOT
#define SCREENSHOT_HAVE_SNAPSHOT 1
#endif

// 狀態 (網頁處理程式 <-> 主迴圈): 0 閒置, 1 已要求, 2 完成可傳送, 3 傳送完畢請釋放, 4 失敗
static std::atomic<int> st{0};
static std::atomic<bool> busy{false};
static void *snap = nullptr;
static uint32_t snap_w = 0, snap_h = 0, snap_stride = 0;
static const uint8_t *snap_data = nullptr;
static std::string token;
static bool started = false;

static void release_snapshot()
{
#ifdef SCREENSHOT_HAVE_SNAPSHOT
    if (snap) {
#if LVGL_VERSION_MAJOR == 9 && LVGL_VERSION_MINOR >= 1
        lv_draw_buf_destroy((lv_draw_buf_t *) snap);
#else
        lv_snapshot_free((lv_image_dsc_t *) snap);
#endif
    }
#endif
    snap = nullptr;
    snap_data = nullptr;
}

/* 在 ESPHome 主迴圈每 100 ms 呼叫: 處理擷取 / 釋放 */
static void poll()
{
    const int s = st.load();
    if (s == 1) {
        release_snapshot();                                        // 上一次沒釋放的緩衝區 (網頁逾時等情況)
#ifdef SCREENSHOT_HAVE_SNAPSHOT
        auto *b = lv_snapshot_take(lv_screen_active(), LV_COLOR_FORMAT_RGB565);
        if (b != nullptr) {
            snap = (void *) b;
            snap_data = (const uint8_t *) b->data;
            snap_w = b->header.w;
            snap_h = b->header.h;
            snap_stride = b->header.stride;
            st = 2;
        } else {
            st = 4;
        }
#else
        st = 4;
#endif
    } else if (s == 3 || s == 4) {
        if (s == 3) { release_snapshot(); st = 0; }
        // s == 4: 等網頁處理程式回報失敗後由它設回 0
    }
}

#ifdef SCREENSHOT_HAVE_HTTPD
static bool authorized(httpd_req_t *req)
{
    const size_t len = httpd_req_get_hdr_value_len(req, "Authorization");
    if (len == 0) return false;
    std::string v(len + 1, '\0');
    if (httpd_req_get_hdr_value_str(req, "Authorization", &v[0], len + 1) != ESP_OK) return false;
    v.resize(len);
    return secure_equal(v, token);
}
static esp_err_t deny(httpd_req_t *req)
{
    httpd_resp_set_status(req, "401 Unauthorized");
    httpd_resp_set_hdr(req, "WWW-Authenticate", "Basic realm=\"HUSKY-bath-panel\"");
    return httpd_resp_send(req, "需要登入", HTTPD_RESP_USE_STRLEN);
}

static esp_err_t h_index(httpd_req_t *req)
{
    if (!authorized(req)) return deny(req);
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req, INDEX_HTML, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t h_bmp(httpd_req_t *req)
{
    if (!authorized(req)) return deny(req);
#ifndef SCREENSHOT_HAVE_SNAPSHOT
    httpd_resp_set_status(req, "501 Not Implemented");
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    return httpd_resp_send(req, "此版本的 LVGL 未啟用截圖功能 (LV_USE_SNAPSHOT)。請回報, 我會改用其他擷取方式。", HTTPD_RESP_USE_STRLEN);
#else
    bool expected = false;
    if (!busy.compare_exchange_strong(expected, true)) {
        httpd_resp_set_status(req, "503 Service Unavailable");
        return httpd_resp_send(req, "忙碌中, 請稍後再試", HTTPD_RESP_USE_STRLEN);
    }
    esp_err_t res = ESP_OK;
    st = 1;                                                        // 要求主迴圈擷取
    int waited = 0;
    while (st.load() == 1 && waited < 5000) { vTaskDelay(pdMS_TO_TICKS(20)); waited += 20; }
    int cur = st.load();
    if (cur == 1) {                                                // 逾時: 取消要求 (若剛好完成, 就當作成功)
        int exp = 1;
        if (st.compare_exchange_strong(exp, 0)) cur = 0; else cur = st.load();
    }
    if (cur == 4) { st = 0; }
    if (cur != 2) {
        httpd_resp_set_status(req, "503 Service Unavailable");
        httpd_resp_set_type(req, "text/plain; charset=utf-8");
        res = httpd_resp_send(req, "擷取失敗 (記憶體不足或逾時)", HTTPD_RESP_USE_STRLEN);
        busy = false;
        return res;
    }
    uint8_t hdr[BMP_HEADER_BYTES];
    bmp_header(hdr, snap_w, snap_h);
    httpd_resp_set_type(req, "image/bmp");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "Content-Disposition", "inline; filename=\"husky-screen.bmp\"");
    res = httpd_resp_send_chunk(req, (const char *) hdr, BMP_HEADER_BYTES);
    const uint32_t row_bytes = snap_w * 2;
    const uint32_t rows_per_chunk = 8;
    for (uint32_t y = 0; y < snap_h && res == ESP_OK; y += rows_per_chunk) {
        const uint32_t n = (snap_h - y) < rows_per_chunk ? (snap_h - y) : rows_per_chunk;
        if (snap_stride == row_bytes) {
            res = httpd_resp_send_chunk(req, (const char *) (snap_data + (size_t) y * snap_stride), (ssize_t) (n * row_bytes));
        } else {                                                   // 列有對齊填充: 逐列送
            for (uint32_t r = 0; r < n && res == ESP_OK; r++)
                res = httpd_resp_send_chunk(req, (const char *) (snap_data + (size_t) (y + r) * snap_stride), (ssize_t) row_bytes);
        }
    }
    if (res == ESP_OK) httpd_resp_send_chunk(req, nullptr, 0);
    st = 3;                                                        // 請主迴圈釋放緩衝區
    int w2 = 0;
    while (st.load() == 3 && w2 < 2000) { vTaskDelay(pdMS_TO_TICKS(20)); w2 += 20; }
    busy = false;
    return res;
#endif
}
#endif  // SCREENSHOT_HAVE_HTTPD

/* Wi-Fi 連上後呼叫 (可重複呼叫, 只會啟動一次) */
static void start(int port, const char *user, const char *pass)
{
    if (started) return;
    token = basic_token(user, pass);
#ifdef SCREENSHOT_HAVE_HTTPD
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.server_port = (uint16_t) port;
    cfg.ctrl_port = (uint16_t) (32800 + (port & 0xFF));            // 不可和 ESPHome 網頁伺服器的控制埠 (預設 32768) 相同
    cfg.max_uri_handlers = 4;
    cfg.stack_size = 6144;
    cfg.lru_purge_enable = true;
    httpd_handle_t h = nullptr;
    if (httpd_start(&h, &cfg) != ESP_OK) { ESP_LOGE(TAG, "網頁伺服器啟動失敗 (port %d)", port); return; }
    httpd_uri_t idx = {}; idx.uri = "/"; idx.method = HTTP_GET; idx.handler = h_index;
    httpd_uri_t bmp = {}; bmp.uri = "/screenshot.bmp"; bmp.method = HTTP_GET; bmp.handler = h_bmp;
    httpd_register_uri_handler(h, &idx);
    httpd_register_uri_handler(h, &bmp);
    started = true;
#ifdef SCREENSHOT_HAVE_SNAPSHOT
    ESP_LOGW(TAG, "螢幕擷取已啟用: http://<設備名稱>.local:%d/ (使用者 %s)", port, user);
#else
    ESP_LOGW(TAG, "網頁已啟用 (port %d), 但此版本 LVGL 未開啟 LV_USE_SNAPSHOT, 擷取不可用", port);
#endif
#else
    ESP_LOGW(TAG, "esp_http_server 不可用, 螢幕擷取停用");
#endif
}

}  // namespace screenshot

#elif !defined(SCREENSHOT_HOST_TEST)
// 沒有 LVGL: 空實作 (讓設定仍可編譯)
namespace screenshot {
static void poll() {}
static void start(int, const char *, const char *) {}
}  // namespace screenshot
#endif
