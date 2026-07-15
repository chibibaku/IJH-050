# IJH-050 ATtiny1604 Hardware Datasheet

ATtiny1604、OLED、LED、プッシュボタン、圧電スピーカーで構成。

- **MCU**: ATtiny1604（megaTinyCore）
- **OLED**: SSD1306（0.96インチ、I²C）
- **LED**: 黄、緑、赤、青（各1個）
- **ボタン**: 4個
- **スピーカー**: パッシブ圧電スピーカー

## ピンアサイン

| 機能       | ピン  | 入出力 | 接続     | 確認 |
| -------- | --- | --- | ------ | -- |
| LED 1    | PA1 | 出力 | 黄     | OK |
| LED 2    | PA2 | 出力 | 緑     | OK |
| LED 3    | PA3 | 出力 | 赤     | OK |
| LED 4    | PA4 | 出力 | 青     | OK |
| Button 1 | PA7 | 入力 | 黄ボタン | OK |
| Button 2 | PA6 | 入力 | 緑ボタン | OK |
| Button 3 | PA5 | 入力 | 赤ボタン | OK |
| Button 4 | PB3 | 入力 | 青ボタン | OK |
| Buzzer   | PB2 | 出力 | スピーカー | OK |
| I²C SCL  | PB0 / SCL | 出力 | OLED用  | OK |
| I²C SDA  | PB1 / SDA | 双方 | OLED用  | OK |
| UPDI     | PA0 | 双方 | 書き込み | OK |

## LED・ボタン・方向対応

### 基本ピン割り当て

| ボタン | LEDピン | LED色 | ボタンピン | 横長画面プレイ時 | 縦長画面プレイ時 |
| -- | -- | -- | -- | -- | -- |
| 1 | PA1 | 黄 | PA7 | 下 | 左 |
| 2 | PA2 | 緑 | PA6 | 左 | 上 |
| 3 | PA3 | 赤 | PA5 | 上 | 右 |
| 4 | PA4 | 青 | PB3 | 右 | 下 |

## 圧電スピーカー

- **ピン**: PB2
- **出力方式**: Arduino `tone()`

## OLED

- **コントローラ**: SSD1306
- **サイズ**: 0.96インチ、128×64
- **通信**: I²C（`0x3C`）
- **ライブラリ**: SSD1306Ascii