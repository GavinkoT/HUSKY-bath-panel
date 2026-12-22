# HUSKY-bath-panel  V2.0.1

Guition ESP32-S3-4848S040 浴室暖風機面板 (ESPHome + LVGL)。ESP 當「面板」, 用 SPI 匯流排直接控制主機, 並整合 Home Assistant。

## 專案結構
```
HUSKY-bath-panel/
├── husky-bath-panel.yaml        主檔: 只放設定值 (substitutions) 與套件清單
├── secrets.yaml.example         複製成 secrets.yaml 後填入 (wifi_ssid / wifi_password / ota_password)
├── packages/
│   ├── 01_hardware.yaml         硬體: 晶片 / PSRAM / 螢幕 / 觸控 / 背光
│   ├── 02_logic.yaml            核心邏輯: 狀態機、設定與運轉時間儲存、每秒計時、更新總排程 (refresh)
│   ├── 03_ui_home.yaml          首頁畫面 + UI 共用資源 (字型、LVGL 基本設定)     ← 自動產生
│   ├── 04_ui_settings.yaml      設定頁 (計時器 / 螢幕 / 資訊 / 確認對話框)        ← 自動產生
│   ├── 05_standby.yaml          貓咪待機頁、休眠、天氣下載                         ← 自動產生
│   ├── 06_homeassistant.yaml    Home Assistant 實體
│   ├── 07_network.yaml          Wi-Fi / API / 韌體更新 (運轉中鎖定) / 時間
│   ├── 08_bus.yaml              匯流排輸出 (GPIO1 MOSI、GPIO2 CLK、GPIO40 DET)
│   ├── 09_bluetooth_proxy.yaml  藍牙代理 (感測器廣播轉 Home Assistant)
│   └── 10_screenshot.yaml       螢幕擷取 (瀏覽器看目前畫面)
├── logic/
│   ├── heater_logic_esphome.h   狀態機 + 面板輔助 (自動產生: core/heater_logic.{h,c} + helpers.h)
│   ├── gh566_out.h              匯流排輸出: 序列器 / DET 策略 / SPI 硬體層
│   ├── screenshot.h             螢幕擷取: 網頁伺服器 + LVGL 截圖 + BMP
│   ├── helpers.h                面板輔助 (設定欄位、儲存、天氣、HA 選單、匯流排目標、OTA 鎖定判斷)
│   └── core/                    狀態機原始碼 (heater_logic.h / .c, 與 ESP-IDF 版共用)
├── assets/                      原有圖片 (PNG)
├── tests/                       電腦端測試 (sh tests/run_tests.sh)
├── tools/                       gen_packages.py (產生畫面套件)、ui_builders.py、make_header.py、export_assets.py
└── parts/                       原始硬體設定範本 (單獨驗證螢幕 / 觸控)
```
套件之間的相依: 02 的 `refresh` 會呼叫 03 `refresh_home_ui`、06 `refresh_ha`、07 `refresh_ota_lock`、08 `refresh_bus`; 01 的觸控喚醒用到 `sleeping` (01 自己定義) 與 `g_sc` (logic)。

## 設定值 (husky-bath-panel.yaml)
| 項目 | 預設 | 說明 |
|---|---|---|
| `name` | `husky-bath-panel` | 設備名稱 / 主機名稱 (小寫英數與 `-`) |
| `version` | `2.0.1` | 韌體版本 (資訊頁顯示 V2.0.1) |
| `weather_lat` / `weather_lon` | 25.051 / 121.382 | 天氣座標 (桃園 / 龜山) |
| `bus_output` | `true` | `false` = 完全不輸出、DET 保持 LOW |
| `bus_mosi_pin` / `bus_clk_pin` / `bus_det_pin` | 1 / 2 / 40 | 匯流排腳位 |
| `bus_det_release_s` | 60 | 設備無作動幾秒後放開 DET |
| `bus_cool_word` | 6 | 熱源停止後的冷卻字 |
| `bus_direct_heat_switch` | `true` | 熱源之間直接切換、不冷卻 |
| `ble_scan_active` / `ble_proxy_active` | `false` / `false` | 藍牙代理: 預設被動 (只收感測器廣播); 控制 Mesh 設備才設 `true` |
| `ble_scan_interval` / `ble_scan_window` | 320ms / 120ms | 掃描參數 (window 越小對 Wi-Fi / 螢幕影響越小) |
| `screenshot_port` / `screenshot_user` | 8080 / husky | 螢幕擷取連接埠與登入使用者 (密碼 = `ota_password`) |

## 安裝
1. 整個資料夾放進 ESPHome 設定資料夾 (含 `assets/`、`logic/`、`packages/`); 複製 `secrets.yaml.example` 為 `secrets.yaml` 並填入 (`ota_password` 不可含 `"` 或 `\`)。
2. 安裝 → 手動下載 → 原廠映像, 用 https://web.esphome.io 以 USB 燒錄 (第一次改名後需要 USB)。
3. 設備名稱從 `guition-bath-panel` 改為 `husky-bath-panel`: Home Assistant 會把它當作新設備 (舊設備與實體可刪除); ESPHome 儀表板請移除舊的 `guition-bath-panel.yaml`。

## 面板功能摘要
- **首頁**: 原版圖片畫面。換氣 (換氣 → 換氣強)、暖房 (沐浴前 → 沐浴中)、涼風、乾燥、24HR、燈、停止、時間 ±10 分。燈完全獨立, 停止鍵不關燈。
- **冷卻**: 乾燥 / 暖房最後 30 秒、運轉滿 10 秒後按停止 (先冷卻 30 秒再停止)、冷卻鎖期間, 停止鍵與時間 +/- 無效, TIMER 顯示冷卻秒數閃爍; 停止滿 5 秒顯示「待機中」。
- **切換規則**: 沐浴前 / 沐浴中 / 乾燥之間**直接切換、不冷卻**; 沐浴前 / 沐浴中 / 乾燥切到換氣 / 換氣強 / 涼風 / 24HR **先冷卻 30 秒再執行新功能**; 冷卻中切換任何功能, 新功能從頭計時、冷卻照舊走完。
- **智能暖房**: 永遠先沐浴前, 沐浴前時間走完才換沐浴中, 首頁按鈕依階段顯示。
- **24HR**: 智能關閉 = 連續 24 小時; 智能開啟 = 每 N 小時 (1 / 2 / 3 / 4 / 6 / 8 / 12) 運轉指定分鐘數, 24 小時內共 24 ÷ N 次, 啟動後立即運轉、之後每 N 小時再運轉。運轉時圖示常亮, 等待時圖示與倒數同步閃爍。
- **設定頁** (右上角齒輪): 計時器 3 頁、螢幕 (亮度 / 休眠 / 待機)、資訊。改的是工作副本, 「儲存」才生效並寫入 flash; 「返回」放棄。
- **待機頁**: 首頁閒置超過設定秒數就進入 (運轉中也可以); 顯示時間 / 日期 / 天氣, 天氣只在收到新資訊時才更新。**休眠**: 沒有功能運轉且閒置超過設定秒數才會發生, 運轉中不休眠; 觸碰放開時喚醒。
- **濾網 / 運轉時間**: 累計總運轉與濾網時間, 超過設定小時數首頁顯示濾網圖示。

## Home Assistant
| 類型 | 實體 |
|---|---|
| 下拉選單 | **Mode 功能**: 停止 / 換氣 / 換氣強 / 沐浴前 / 沐浴中 / 乾燥 / 涼風 / 24HR (顯示實際狀態) |
| 開關 | Light 燈、**REMOTE 遠端加熱** (沐浴前 / 沐浴中 / 乾燥從 HA 選擇時需先打開) |
| 按鈕 | Stop 停止、TIME + 時間加 (10 分鐘)、TIME − 時間減 (10 分鐘)、Filter Reset 濾網重置 |
| 感測器 | Status、Remaining、Filter Hours、Total Hours、Running、Cooling、Filter Due、Bus Output、OTA Lock |

實體名稱帶英文前綴, 因為 ESPHome 會把名稱轉成英文 ID, 純中文名稱會全部變成 `_` 而重複。

## 匯流排 (SPI, 每 10.24 ms 一個畫面, mode 0、MSB 先送、250 kHz)
| 訊號 | 腳位 | 說明 |
|---|---|---|
| MOSI (資料) | GPIO1 | `bus_mosi_pin` |
| CLK (時脈) | GPIO2 | `bus_clk_pin` |
| DET (面板偵測) | GPIO40 | HIGH = 有面板 (電晶體導通, DET 被拉低); LOW = 沒有面板 |

GPIO1 / GPIO2 / GPIO40 是這塊板子的板載繼電器驅動腳, 不要在這些繼電器接點上接負載。

**DET 流程**
1. 開機最早拉 LOW (主機判定沒有面板) → 螢幕 / Wi-Fi 初始化 → 等 500 ms → 拉 HIGH。
2. **設備無作動 60 秒後放開 DET** (拉 LOW, 同時停止送畫面), **下次啟動才重新拉 HIGH**。「無作動」= 沒有功能運轉 (**24HR 智能等待中也算**)、燈不亮、主機已回到待機。**運轉中 (含停止後的散熱) 不放開。**
3. 重新拉 HIGH 後先送約 0.5 秒待機畫面, 讓主機偵測到面板, 再開始啟動序列。燈亮著時 DET 不放開; 按燈也會重新拉起 DET。
4. DET 狀態會顯示在 HA 的 **Bus Output** (放開時顯示「DET 已放開（設備無作動）」), Logs 也有記錄。

**畫面對照**
| 面板狀態 | 送給主機 |
|---|---|
| 待機 | 8 時脈 `00` |
| 換氣 (弱) | `E1 00` ×299 → `E1 20` ×299 → `E1 10` |
| 換氣 (強) / 24HR 運行 | `E1 00` ×299 → `E1 20` |
| 涼風 | `D2 00` ×299 → `D2 05` |
| 乾燥 | `2D 00` ×299 → `2D 0D` |
| 暖房 沐浴前 | `78 00` ×299 → `78 0D` |
| 暖房 沐浴中 | `1E 00` ×299 → `1E 0D` ×299 → `1E 0E` ×400 → `1E 8E` |
| 停止 | `55 00` ×199 → 待機 |
| 熱源停止 / 冷卻中 | `55 06` ×199 → 8 時脈 `06` ×2644 (約 27 秒) → 待機 |
| 燈 (切換) | 最後一個位元組 `\| 0x40` 常駐 |

## 藍牙代理 (讓訊號弱的電池型感測器連回 Home Assistant)
`09_bluetooth_proxy.yaml` 把這塊面板變成標準 ESPHome 藍牙代理。電池型藍牙感測器 (溫濕度 / 門窗 / 人體, MiBeacon) 只是定時廣播, 面板在附近「聽」到後轉給 Home Assistant, 不需要連線, 也不需要動網關。預設是**被動模式** (只收廣播、掃描佔空比低), 對螢幕和 Wi-Fi 影響最小。

**使用方式**
1. 燒錄這個版本, HA 的 ESPHome 整合會多出藍牙代理功能 (設備頁可看到)。
2. 感測器靠近面板時, HA 會在「設備與服務」自動發現 (Xiaomi BLE 整合), 加入時若要求 `bindkey` (加密感測器), 請用小米雲端金鑰取得工具取得。
3. 感測器放在面板附近 (比離網關或 HA 更近的位置) 才有幫助。

**要知道的事**
- 這條路是「感測器 → 面板 → HA」, 資料**不會經過小米網關**, 所以米家 App 裡由網關觸發的場景, 看不到走這條路的資料; Home Assistant 的自動化可以用。
- 只適用藍牙感測器。**Zigbee 設備不行** (ESP32-S3 沒有 Zigbee 無線電)。
- 若感測器是綁在網關上的 BLE Mesh 設備, 要在 HA 解密需要 Mesh 的 NetKey / AppKey: 可搭配 [elvin-li/esphome-xiaomi-mesh](https://github.com/elvin-li/esphome-xiaomi-mesh) (HA 端 HACS 整合), 並把 `ble_scan_active`、`ble_proxy_active` 設 `true`、掃描參數調到 `1100ms`; 我無法確認你的網關能不能匯出金鑰。
- 藍牙與 Wi-Fi 共用天線。若**螢幕抖動、Wi-Fi 不穩或編譯空間不足**, 先調小 `ble_scan_window`, 仍不行就在主檔把 `ble:` 那一行註解掉。
- 匯流排送出的 SPI 畫面由硬體週邊送出, 不受藍牙影響; 兩個位元組之間約 7 µs 的間隔是軟體延遲, 開啟藍牙後請觀察主機是否正常動作。

## 螢幕擷取 (瀏覽器看目前畫面)
`10_screenshot.yaml` 在面板上另開一個小網頁伺服器 (ESP-IDF `esp_http_server`, 連接埠 8080, 不影響 ESPHome 原有網頁):
- `http://husky-bath-panel.local:8080/` — 預覽頁 (按鈕重新擷取, 可勾選每 5 秒自動更新)
- `http://husky-bath-panel.local:8080/screenshot.bmp` — 目前螢幕的 BMP 圖片 (480×480)
- 需要登入: 使用者 `husky` (`screenshot_user`), 密碼 = `secrets.yaml` 的 `ota_password`。這是 HTTP 基本認證, 密碼在區網內以明文 (Base64) 傳送, 請只在可信任的區網使用, 不要對外開放這個連接埠。
- 運作方式: 網頁處理程式送出「請擷取」, 主迴圈 (每 100 ms) 用 LVGL 的 `lv_snapshot_take()` 抓下目前畫面, 再以 BMP 分段回傳。截圖時主迴圈會短暫忙碌 (約數百毫秒), 匯流排輸出由硬體計時, 不受影響。
- 擷取的是「目前顯示的頁面」; 想截設定頁就先在面板上切過去, 再按重新擷取。
- **依賴 LVGL 的截圖功能 (`LV_USE_SNAPSHOT`)**: 套件用 `CONFIG_LV_USE_SNAPSHOT` 要求啟用。若 ESPHome 的 LVGL 沒有採用這個選項, 網頁會顯示「此版本的 LVGL 未啟用截圖功能」, 其他功能不受影響 (請回報給我, 我再換擷取方式)。擷取失敗 (記憶體不足) 時網頁會顯示「擷取失敗」。
- 依賴 `07_network.yaml` 的 `captive_portal` (它會帶入網頁伺服器元件); 傳送約 450 KB 時 Wi-Fi 較忙, 之前遇過的螢幕抖動可能短暫出現。
- 不需要時, 在主檔把 `screenshot:` 那一行註解掉。

## 運轉中禁止韌體更新
運轉中 (含 24HR 智能等待、停止後主機散熱中) 時, 韌體會把 OTA 密碼換成隨機密碼, 更新端驗證失敗被拒絕 (ESPHome 儀表板顯示驗證錯誤); 停止且主機回到待機後自動還原。HA 的 **OTA Lock** 顯示目前是否鎖定。USB 燒錄不受影響。

## 設備名稱在路由器 (UniFi) 跳動
原因是 ESP-IDF 預設主機名稱是 `espressif`, 連線初期 DHCP 會先送它, 之後才換成專案名稱。已在 `01_hardware.yaml` 把預設主機名稱設為專案名稱 (`CONFIG_LWIP_LOCAL_HOSTNAME: ${name}`), 讓 DHCP 一開始就是 `husky-bath-panel`。更新後若 UniFi 仍顯示舊名稱, 在 UniFi 重新整理 / 重新命名該用戶端。

## 重新產生與測試
```
python3 tools/gen_packages.py                       # 產生 packages/03_ui_home / 04_ui_settings / 05_standby
python3 tools/make_header.py > logic/heater_logic_esphome.h
sh tests/run_tests.sh                               # 匯流排序列器 / DET、狀態機、標頭同步、YAML 套件檢查
```
新增中文字串後請重新執行 `gen_packages.py` (字型字元清單自動產生)。圖片從原專案匯出: `python3 tools/export_assets.py <原專案 main 資料夾> assets`。

## 授權與免責聲明

本專案以 [MIT License](LICENSE) 授權。

**免責聲明**：本專案為個人 DIY 改造紀錄，涉及浴室暖風機主機的控制與供電改裝
（12V→5V 電源、DET 驅動、SPI 匯流排控制）。暖風機屬於加熱電器，改裝或接線錯誤
可能造成設備損壞、過熱、火災或人身傷害。使用、複製或修改本專案前，請自行確認
你的主機型號、電壓與接線與本專案相符，並具備相應的電子與電工知識；不確定時請
諮詢合格專業人員。作者不保證本專案適用於任何特定設備或用途，亦不對因使用本
專案所造成的任何直接或間接損失負責。使用本專案即表示你自行承擔全部風險。
