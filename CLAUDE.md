# 電子雞（ESP32 虛擬寵物）— 專案說明

> 這份文件是交接給 Claude Code 的完整規格。放在專案根目錄，Claude Code 會自動讀取。
> 接線圖見 `wiring_diagram.png`（同一份圖的向量版為 `wiring_diagram.svg`）。

## 0. 給 Claude Code 的工作方式

- 語言與框架：**C + ESP-IDF v5.x**（內建 FreeRTOS）。不要用 Arduino 框架，也不要把所有東西寫在單一迴圈裡；這是微處理機課程期末專題，評分重點是中斷、Timer、周邊介面與 RTOS 的運用。
- 腳位與硬體以本文件第 3 節為準。要改腳位前先問我，並同步更新本文件與接線圖。
- 每個硬體模組先寫一支獨立測試程式（或測試模式）確認能動，再整合進主程式。
- 依第 8 節的里程碑順序開發，先做 MVP，每完成一個里程碑就停下來讓我在實機上驗證。
- 所有可調參數（腳位、時間、門檻、數值增減）集中在 `main/app_config.h`，不要散落在程式各處。
- 程式註解用繁體中文或英文皆可，識別字用英文。
- 小步 commit，commit 訊息寫清楚做了什麼。

## 1. 專案背景

- 課程：微處理機期末 project。
- 題目：可互動的電子雞（虛擬寵物）。寵物的數值會隨時間變化，使用者用按鍵、觸控、搖晃、光線、拍手和牠互動，回饋則有 OLED 動畫、喇叭音效與音樂、震動。
- 不需要連網或和其他裝置連線，重點放在養成過程與互動。
- 組裝方式：麵包板，USB 供電。
- 角色要原創設計，不可使用既有作品（例如 Tamagotchi 或其他 IP）的角色造型。

## 2. 硬體清單（已全部到貨，腳位標示依實物照片確認）

| 零件 | 型號／外觀 | 腳位標示 | 備註 |
|---|---|---|---|
| ESP32 開發板 | 安信可 NodeMCU-32S，38Pin，ESP-32S 模組，CH340C，Micro USB | — | 原版 ESP32（有電容觸控、I2S、內建 DAC）。Windows 需裝 CH340 驅動 |
| OLED | 0.96 吋 SSD1306，128×64，I2C | GND、VDD、SCK、SDA | SCK 即 SCL；I2C 位址預設 0x3C |
| 六軸加速度計 | MPU-6050（GY-521，藍板） | VCC、GND、SCL、SDA、XDA、XCL、AD0、INT | **排針需自行焊接**。AD0 不接 → 位址 0x68 |
| I2S 功放 | MAX98357A（已焊排針，附綠色喇叭螺絲端子） | VIN、GND、SD、GAIN、DIN、BCLK、LRC、喇叭 +/− | SD、GAIN 不接：增益 9dB，輸出 (L+R)/2 單聲道 |
| 喇叭 | 圓形全頻小喇叭 | +、− | **阻抗與功率待確認**（4Ω 或 8Ω，看背面標示） |
| 光敏電阻模組 | 藍板，LM393 比較器＋可變電阻 | VCC、GND、DO、AO | 只用 AO（類比）；DO 不接 |
| 聲音感測模組 | 紅板，駐極體麥克風＋比較器＋可變電阻 | DO、+、G、AO | 只用 DO（數位，拍手偵測）；AO 不接（選用時接 GPIO36） |
| 震動馬達模組 | 扁平震動馬達，板上已有驅動電路 | IN、VCC、GND | IN 可直接接 GPIO |
| 輕觸按鍵 ×4 | 12×12mm 4 腳 DIP，黃色鍵帽 | — | 4 腳中同側兩兩相通，接線取對角兩腳最保險 |
| 導電銅箔膠帶 | 5mm 寬 | — | 貼在外殼當「摸頭」觸控區，用杜邦線金屬頭壓在銅箔下 |
| 杜邦線、麵包板 | 830 孔麵包板 | — | 38Pin 板子較寬，建議兩塊麵包板並排跨接 |

## 3. 腳位分配（唯一依據）

| 功能 | 模組腳位 | ESP32 腳位 | 介面／設定 |
|---|---|---|---|
| I2C SDA | OLED SDA、MPU-6050 SDA | **GPIO21** | I2C master，400 kHz，外部模組已有上拉 |
| I2C SCL | OLED SCK、MPU-6050 SCL | **GPIO22** | 同上，OLED 與 MPU-6050 共用匯流排 |
| MPU-6050 中斷 | INT | **GPIO4** | 輸入，上升緣中斷（動作偵測） |
| I2S LRC（WS） | LRC | **GPIO25** | I2S0 std mode |
| I2S BCLK | BCLK | **GPIO26** | 同上 |
| I2S DIN | DIN | **GPIO27** | ESP32 輸出資料給功放 |
| 光敏 AO | AO | **GPIO34** | ADC1_CH6，oneshot，12 dB 衰減 |
| 聲音 DO | DO | **GPIO35** | 輸入（此腳無內部上拉，模組已有），中斷 |
| 震動馬達 | IN | **GPIO32** | LEDC PWM（例如 1 kHz、8~10 bit） |
| 觸控墊 | 銅箔 | **GPIO33**（Touch T8） | 電容觸控，開機時校正門檻 |
| 按鍵 K1「左」 | 一腳 | **GPIO13** | 輸入＋內部上拉，另一腳接 GND，按下為 0 |
| 按鍵 K2「右」 | 一腳 | **GPIO14** | 同上 |
| 按鍵 K3「確定」 | 一腳 | **GPIO16** | 同上 |
| 按鍵 K4「返回」 | 一腳 | **GPIO17** | 同上 |

按鍵功能分配是建議值，可在 `app_config.h` 調整。

### 電源

| 電源軌 | 來源 | 供電對象 |
|---|---|---|
| 3V3 | ESP32 3V3 腳 | OLED、MPU-6050、光敏模組、聲音模組 |
| 5V | ESP32 5V（VIN）腳（USB 5V） | MAX98357A 的 VIN、震動馬達 VCC |
| GND | ESP32 GND（三支都可） | 所有模組共地 |

- 選配：5V 與 GND 之間並一顆 100µF 電容，減少喇叭和馬達造成的電壓下陷。

## 4. 硬體注意事項（寫程式時也要遵守）

- ESP32 的 GPIO 只能承受 3.3V，任何 5V 訊號都不可接到 GPIO。
- **不要使用** strapping 腳 GPIO0、2、5、12、15，以及 Flash 腳 GPIO6～11（SD0～SD3、CMD、CLK）。
- GPIO34～39 只能當輸入，而且沒有內部上拉／下拉。
- 類比輸入只用 ADC1（GPIO32～39）。ADC2 在 Wi-Fi 啟用時不能用，雖然本專案不開 Wi-Fi，也保持這個原則。
- 喇叭只接功放輸出，不可直接接 GPIO。
- 沒用到的輸入腳不要讀；要讀就設好上拉或下拉，避免浮空。

## 5. 軟體架構

### 5.1 專案結構（建議）

```
main/
  main.c                 初始化硬體、建立 Task、Queue、Mutex、Event Group
  app_config.h           所有腳位與可調參數
  drivers/
    i2c_bus.c/.h         I2C master bus 與共用 Mutex
    ssd1306.c/.h         OLED 驅動（自己寫：初始化指令、frame buffer、畫點陣圖與字）
    mpu6050.c/.h         MPU-6050 驅動（暫存器層級：喚醒、量程、動作偵測中斷、讀加速度與溫度）
    audio_i2s.c/.h       I2S std 模式輸出，DMA
    buttons.c/.h         GPIO 中斷＋去彈跳
    touch.c/.h           電容觸控（ESP32 原版用 touch_pad API）
    light.c/.h           ADC oneshot
    sound.c/.h           聲音 DO 中斷
    vibration.c/.h       LEDC PWM
  tasks/
    pet_task.c           寵物邏輯
    ui_task.c            選單、畫面、輸入事件
    sensor_task.c        感測器讀取與判斷
    audio_task.c         音效與音樂播放
  pet/
    pet_state.c/.h       寵物狀態結構與規則
    sprites.h            點陣圖 C 陣列（由工具轉檔產生）
    sounds.h             音效／旋律定義
  storage/
    save.c/.h            NVS 存檔
tools/
  png2c.py               PNG 轉 C 陣列（OLED 點陣圖，1-bit）
  wav2pcm.py             WAV 轉 PCM（若音效存成陣列或 SPIFFS 檔）
partitions.csv           若用 SPIFFS／LittleFS 存音檔，自訂分割表
```

### 5.2 FreeRTOS Task

| Task | 優先權 | 核心 | 職責 |
|---|---|---|---|
| `audio_task` | 最高 | Core 1（`xTaskCreatePinnedToCore`） | 從播放佇列取音效，產生／讀取 PCM，以 I2S DMA 輸出；等 DMA 緩衝時阻塞 |
| `sensor_task` | 中高 | Core 0 | 用 `vTaskDelayUntil` 固定週期讀光敏 ADC；被 MPU-6050 INT 的 Task Notification 叫醒後讀加速度、判斷搖晃力道與翻轉；讀 MPU-6050 溫度 |
| `ui_task` | 中 | Core 0 | 從事件 Queue 取按鍵、觸控、拍手、感測事件；處理選單；約 10～20 fps 更新 OLED |
| `pet_task` | 中低 | Core 0 | 由 Software Timer 每秒驅動：數值衰減、成長、生病、隨機事件、觸發存檔 |

### 5.3 同步與通訊（每一項都要實際用到，報告會展示）

- **Queue**：所有 ISR 只做最少的事，用 `xQueueSendFromISR` 把事件（按鍵、拍手）丟進 `input_event_queue`；另有 `audio_cmd_queue` 讓其他 Task 請 `audio_task` 播放音效。
- **Task Notification**：MPU-6050 INT 的 ISR 用 `vTaskNotifyGiveFromISR` 叫醒 `sensor_task`（比 Queue 輕量，報告中比較兩者）。
- **Mutex**：
  - `i2c_mutex`：OLED 和 MPU-6050 共用 I2C，任何 I2C 存取都要先取得它（利用優先權繼承避免優先權反轉）。
  - `pet_mutex`：保護寵物狀態結構，`pet_task`、`ui_task`、`sensor_task` 都會讀寫。
- **Event Group**：系統狀態旗標，例如 `EVT_SLEEPING`、`EVT_SICK`、`EVT_AUDIO_PLAYING`、`EVT_TIME_ACCEL`。睡眠中 `sensor_task` 降低取樣頻率，`ui_task` 顯示睡覺畫面。
- **Software Timer**：`xTimerCreate` 的 1 秒週期 timer 驅動 `pet_task`；時間加速模式下改成 ×60。
- ISR 與 Task 共用的變數加 `volatile`；ISR 內不可呼叫會阻塞的 API、不可 `printf`。

### 5.4 除錯與展示功能

- 序列埠每隔幾秒印出寵物所有數值與狀態。
- 序列埠指令或隱藏按鍵組合印出 `vTaskGetRunTimeStats`（各 Task CPU 使用率）與 `uxTaskGetStackHighWaterMark`（剩餘堆疊）；需在 menuconfig 開啟 run time stats 相關選項。
- **時間加速**：隱藏按鍵組合（建議同時長按 K3＋K4 三秒）切換 ×1／×60，Demo 時才看得到餓、生病、進化。

### 5.5 低功耗（後期加分項）

- 寵物睡覺且一段時間無操作時進入 light sleep，以按鍵 GPIO 或 timer 喚醒；可研究 FreeRTOS tickless idle。

## 6. 遊戲功能規格

### 6.1 數值（0～100，初始建議值，可在 `app_config.h` 調）

| 數值 | 下降／變化 | 影響 |
|---|---|---|
| 飽足 | 隨時間下降 | 太低扣健康、心情；觸發「肚子餓」提醒 |
| 心情 | 隨時間緩慢下降；摸頭、玩耍、小遊戲上升 | 太低時不想玩 |
| 清潔 | 便便未清、時間經過下降；洗澡、清便便回升 | 太低易生病 |
| 體力 | 清醒時下降、睡覺回升；玩耍消耗 | 太低會想睡 |
| 健康 | 由其他數值長期偏低造成下降；看醫生回升 | 太低生病，持續過久死亡 |

另有：年齡、體重（吃太多點心變胖）、照顧分數（決定進化分歧）。

### 6.2 成長

- 階段：蛋 → 幼年 → 成年 → 老年 →（壽終或照顧不周死亡）。
- 進化分歧：依照顧分數長成不同型態（至少兩種成年型態）。
- 會生病；放著不管會死亡，死亡後可重新孵蛋。

### 6.3 選單（按鍵操作）

| 選項 | 效果 |
|---|---|
| 餵食 → 正餐 | 飽足上升 |
| 餵食 → 點心 | 心情上升；吃太多體重增加 |
| 清便便 | 清潔回升（便便會隨時間出現在畫面上） |
| 洗澡 | 清潔回升；清潔太低時角色身上出現臭味符號 |
| 看醫生 | 吃藥治病；治療期間不能玩小遊戲 |
| 小遊戲 | 猜左右、反應速度，贏了加心情、扣體力 |
| 狀態頁 | 顯示各數值、年齡、體重、階段 |

### 6.4 感測互動

| 互動 | 感測器 | 效果 |
|---|---|---|
| 摸頭 | 銅箔觸控 | 心情上升；短時間內一直摸會不耐煩 |
| 搖一搖 | MPU-6050 | 輕搖＝玩耍（加心情、扣體力）；用力搖＝頭暈動畫、扣心情 |
| 翻轉 | MPU-6050 | 把機器倒過來，寵物倒立或抗議 |
| 冷熱 | MPU-6050 內建溫度 | 太冷發抖、太熱吐舌頭（晶片溫度為近似值，門檻要實測） |
| 關燈 | 光敏 AO | 天黑自動去睡覺，天亮醒來 |
| 拍手 | 聲音 DO | 叫醒寵物；睡覺時被吵醒會生氣、扣心情 |

### 6.5 回饋

- **OLED 動畫**：每種狀態 2～3 格點陣圖（16×16 或 32×32），包含待機、吃東西、睡覺、生病、頭暈、生氣、開心、進化、死亡。
- **喇叭**：叫聲、提示音、進化音樂、背景旋律。可先用軟體合成方波旋律（chiptune），再加 PCM 取樣音效；PCM 建議 16 kHz、16-bit、單聲道，存在 Flash（陣列或 SPIFFS／LittleFS）。音樂請用自己創作或可自由使用的素材。
- **震動**：肚子餓、要便便、生病時震動提醒，用 PWM 做出不同節奏。
- **隨機事件**：撒嬌、作夢、自己跳舞。

### 6.6 存檔

- 用 NVS 存寵物狀態。只在睡覺時、重要事件後、或每隔數分鐘寫一次，避免頻繁寫入。
- 開機讀回狀態；沒有存檔就從蛋開始。

## 7. 程式品質要求

- 主迴圈與 Task 內不可用長時間 busy wait 或長 `vTaskDelay` 卡住輸入反應。
- 按鍵去彈跳：連續 2～3 次（約 10 ms 間隔）讀到相同值才算數；支援短按與長按。
- 驅動層與遊戲邏輯分開，驅動層不知道寵物的存在。
- 所有 ESP-IDF API 回傳值要檢查（`ESP_ERROR_CHECK` 或適當處理）。
- 開機時依序初始化並在序列埠印出每個模組的初始化結果（例如 `MPU6050 WHO_AM_I = 0x68 OK`），方便排查接線。

## 8. 開發里程碑

| # | 里程碑 | 完成條件 |
|---|---|---|
| 1 | 環境與 Hello | ESP-IDF 專案可編譯燒錄，序列埠輸出正常 |
| 2 | 各模組單獨測試 | OLED 顯示文字；MPU-6050 讀到 WHO_AM_I 與加速度；按鍵事件印出；觸控數值印出；光敏 ADC 數值隨遮光變化；拍手觸發中斷；震動馬達依 PWM 強弱震動；喇叭播出測試音 |
| 3 | RTOS 骨架 | 四個 Task、Queue、Mutex、Event Group、Software Timer 建好；run time stats 可印出 |
| 4 | MVP | 寵物畫面、選單、數值隨時間下降、餵食與清理、NVS 存檔、時間加速 |
| 5 | 養成完整 | 成長階段、進化分歧、生病與死亡、小遊戲、隨機事件 |
| 6 | 感測互動 | 依序加入摸頭 → 光敏睡覺 → 搖晃與翻轉 → 拍手 → 冷熱 |
| 7 | 音效與音樂 | 各事件音效、背景旋律、進化音樂 |
| 8 | 收尾 | 低功耗、參數平衡、Demo 腳本、報告用的架構圖與數據 |

## 9. 待確認事項

- 喇叭阻抗與功率（背面標示），以及喇叭是否已有導線。
- 按鍵的功能分配是否照第 3 節。
- 使用的 ESP-IDF 確切版本。
- Demo 日期與報告格式（影響里程碑排程）。
