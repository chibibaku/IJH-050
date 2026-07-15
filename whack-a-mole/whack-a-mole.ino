/*
  ATtiny1604 縦型OLED 電子もぐらたたき

  OLED:
    SSD1306 128x64
    I2Cアドレス: 0x3C
    縦向き論理解像度: 64x128

  ボタン配置:
             緑
              ◆

       黄 ◆       ◆ 赤

              ◆
             青

  配線:
    黄LED     PA1
    緑LED     PA2
    赤LED     PA3
    青LED     PA4

    黄ボタン   PA7
    緑ボタン   PA6
    赤ボタン   PA5
    青ボタン   PB3

    ブザー     PB2

  操作:
    タイトル:
      どれかのボタンで開始

    ゲーム中:
      モグラが出た位置に対応するボタンを押す

    ゲームオーバー:
      緑ボタン: もう一度
      赤ボタン: タイトルへ戻る
*/

#include <Arduino.h>
#include <Wire.h>
#include <avr/pgmspace.h>

// ============================================================
// ピン設定
// ============================================================

const uint8_t LED_PINS[4] = {
  PIN_PA1,  // 黄
  PIN_PA2,  // 緑
  PIN_PA3,  // 赤
  PIN_PA4   // 青
};

const uint8_t BUTTON_PINS[4] = {
  PIN_PA7,  // 黄
  PIN_PA6,  // 緑
  PIN_PA5,  // 赤
  PIN_PB3   // 青
};

const uint8_t BUZZER_PIN = PIN_PB2;

// ボタン番号
const uint8_t BUTTON_YELLOW = 0;
const uint8_t BUTTON_GREEN  = 1;
const uint8_t BUTTON_RED    = 2;
const uint8_t BUTTON_BLUE   = 3;

// ============================================================
// OLED設定
// ============================================================

const uint8_t OLED_ADDRESS = 0x3C;

// SSD1306の実解像度
const uint8_t OLED_WIDTH  = 128;
const uint8_t OLED_HEIGHT = 64;

// 縦向き論理解像度
const uint8_t SCREEN_WIDTH  = 64;
const uint8_t SCREEN_HEIGHT = 128;

// SSD1306の1ページ分だけRAMに保持
uint8_t pageBuffer[OLED_WIDTH];

uint8_t currentPhysicalPage = 0;

// ============================================================
// ゲーム速度設定
// ============================================================

// ゲーム時間
const uint32_t GAME_TIME_MS = 30000UL;

// ゲーム開始直後のモグラ表示時間
const uint16_t MOLE_TIME_START_MS = 900;

// ゲーム終盤のモグラ表示時間
const uint16_t MOLE_TIME_MIN_MS = 280;

// モグラが引っ込んでから次に出るまで
const uint16_t NEXT_MOLE_DELAY_MIN_MS = 80;
const uint16_t NEXT_MOLE_DELAY_MAX_MS = 200;

// 間違ったボタンを押した場合の減点
const uint8_t WRONG_PRESS_PENALTY = 1;

// ============================================================
// モグラ配置
// ============================================================

struct MolePosition {
  int8_t x;
  int16_t y;
  char label;
  uint8_t buttonIndex;
};

/*
          緑

    黄          赤

          青
*/
const MolePosition MOLE_POSITIONS[4] = {
  {
    17,
    59,
    'Y',
    BUTTON_YELLOW
  },
  {
    32,
    32,
    'G',
    BUTTON_GREEN
  },
  {
    47,
    59,
    'R',
    BUTTON_RED
  },
  {
    32,
    86,
    'B',
    BUTTON_BLUE
  }
};

// ============================================================
// ゲーム状態
// ============================================================

enum GameState {
  STATE_TITLE,
  STATE_COUNTDOWN,
  STATE_PLAYING,
  STATE_GAMEOVER
};

GameState gameState = STATE_TITLE;

int8_t activeMole = -1;
int8_t lastMole = -1;

uint16_t score = 0;
uint16_t highScore = 0;
uint16_t misses = 0;

uint32_t gameStartTime = 0;
uint32_t moleAppearTime = 0;
uint32_t nextMoleTime = 0;

uint8_t countdownNumber = 3;
uint32_t countdownChangeTime = 0;

// ============================================================
// ボタン入力
// ============================================================

const uint16_t DEBOUNCE_MS = 18;

bool buttonStable[4] = {
  false,
  false,
  false,
  false
};

bool buttonPrevious[4] = {
  false,
  false,
  false,
  false
};

bool buttonRawPrevious[4] = {
  false,
  false,
  false,
  false
};

uint32_t buttonChangeTime[4] = {
  0,
  0,
  0,
  0
};

// ============================================================
// 5x7フォント
// ============================================================

struct Glyph {
  char character;
  uint8_t columns[5];
};

/*
  各データは縦5列 × 横7ピクセル。
  BやEを含めて標準的な5x7形状に統一。
*/
const Glyph FONT[] PROGMEM = {
  {' ', {0x00, 0x00, 0x00, 0x00, 0x00}},
  {'!', {0x00, 0x00, 0x5F, 0x00, 0x00}},
  {'-', {0x08, 0x08, 0x08, 0x08, 0x08}},
  {':', {0x00, 0x36, 0x36, 0x00, 0x00}},

  {'0', {0x3E, 0x51, 0x49, 0x45, 0x3E}},
  {'1', {0x00, 0x42, 0x7F, 0x40, 0x00}},
  {'2', {0x42, 0x61, 0x51, 0x49, 0x46}},
  {'3', {0x21, 0x41, 0x45, 0x4B, 0x31}},
  {'4', {0x18, 0x14, 0x12, 0x7F, 0x10}},
  {'5', {0x27, 0x45, 0x45, 0x45, 0x39}},
  {'6', {0x3C, 0x4A, 0x49, 0x49, 0x30}},
  {'7', {0x01, 0x71, 0x09, 0x05, 0x03}},
  {'8', {0x36, 0x49, 0x49, 0x49, 0x36}},
  {'9', {0x06, 0x49, 0x49, 0x29, 0x1E}},

  {'A', {0x7E, 0x11, 0x11, 0x11, 0x7E}},
  {'B', {0x7F, 0x49, 0x49, 0x49, 0x36}},
  {'C', {0x3E, 0x41, 0x41, 0x41, 0x22}},
  {'D', {0x7F, 0x41, 0x41, 0x22, 0x1C}},
  {'E', {0x7F, 0x49, 0x49, 0x49, 0x41}},
  {'F', {0x7F, 0x09, 0x09, 0x09, 0x01}},
  {'G', {0x3E, 0x41, 0x49, 0x49, 0x7A}},
  {'H', {0x7F, 0x08, 0x08, 0x08, 0x7F}},
  {'I', {0x00, 0x41, 0x7F, 0x41, 0x00}},
  {'K', {0x7F, 0x08, 0x14, 0x22, 0x41}},
  {'L', {0x7F, 0x40, 0x40, 0x40, 0x40}},
  {'M', {0x7F, 0x02, 0x0C, 0x02, 0x7F}},
  {'N', {0x7F, 0x04, 0x08, 0x10, 0x7F}},
  {'O', {0x3E, 0x41, 0x41, 0x41, 0x3E}},
  {'P', {0x7F, 0x09, 0x09, 0x09, 0x06}},
  {'R', {0x7F, 0x09, 0x19, 0x29, 0x46}},
  {'S', {0x46, 0x49, 0x49, 0x49, 0x31}},
  {'T', {0x01, 0x01, 0x7F, 0x01, 0x01}},
  {'U', {0x3F, 0x40, 0x40, 0x40, 0x3F}},
  {'V', {0x1F, 0x20, 0x40, 0x20, 0x1F}},
  {'W', {0x3F, 0x40, 0x38, 0x40, 0x3F}},
  {'Y', {0x07, 0x08, 0x70, 0x08, 0x07}}
};

const uint8_t FONT_COUNT =
  sizeof(FONT) / sizeof(FONT[0]);

// ============================================================
// OLED低レベル処理
// ============================================================

void oledCommand(uint8_t command) {
  Wire.beginTransmission(OLED_ADDRESS);
  Wire.write(0x00);
  Wire.write(command);
  Wire.endTransmission();
}

void oledInit() {
  delay(50);

  const uint8_t commands[] = {
    0xAE,       // Display OFF
    0xD5, 0x80, // Clock divide
    0xA8, 0x3F, // Multiplex 1/64
    0xD3, 0x00, // Display offset
    0x40,       // Start line
    0x8D, 0x14, // Charge pump ON
    0x20, 0x00, // Horizontal addressing
    0xA1,       // Segment remap
    0xC8,       // COM scan direction
    0xDA, 0x12, // COM pins
    0x81, 0x7F, // Contrast
    0xD9, 0xF1, // Pre-charge
    0xDB, 0x40, // VCOMH
    0xA4,       // RAM display
    0xA6,       // Normal display
    0x2E,       // Scroll OFF
    0xAF        // Display ON
  };

  for (uint8_t i = 0; i < sizeof(commands); i++) {
    oledCommand(commands[i]);
  }
}

void oledSetPhysicalPage(uint8_t page) {
  oledCommand(0xB0 | page);
  oledCommand(0x00);
  oledCommand(0x10);
}

void clearPageBuffer() {
  memset(pageBuffer, 0, sizeof(pageBuffer));
}

void oledSendPageBuffer() {
  oledSetPhysicalPage(currentPhysicalPage);

  // Wireのバッファサイズを考慮し16バイト単位で送信
  for (
    uint8_t offset = 0;
    offset < OLED_WIDTH;
    offset += 16
  ) {
    Wire.beginTransmission(OLED_ADDRESS);
    Wire.write(0x40);

    for (uint8_t i = 0; i < 16; i++) {
      Wire.write(pageBuffer[offset + i]);
    }

    Wire.endTransmission();
  }
}

void oledClear() {
  for (uint8_t page = 0; page < 8; page++) {
    currentPhysicalPage = page;
    clearPageBuffer();
    oledSendPageBuffer();
  }
}

// ============================================================
// 縦向き描画
// ============================================================

/*
  論理座標:
    x: 0～63
    y: 0～127

  実OLED座標:
    physicalX = logicalY
    physicalY = 63 - logicalX
*/
void drawPixel(
  int8_t x,
  int16_t y,
  bool color = true
) {
  if (
    x < 0 ||
    x >= SCREEN_WIDTH ||
    y < 0 ||
    y >= SCREEN_HEIGHT
  ) {
    return;
  }

  uint8_t physicalX = (uint8_t)y;
  uint8_t physicalY = 63 - (uint8_t)x;

  uint8_t targetPage = physicalY >> 3;

  if (targetPage != currentPhysicalPage) {
    return;
  }

  uint8_t mask = 1 << (physicalY & 0x07);

  if (color) {
    pageBuffer[physicalX] |= mask;
  } else {
    pageBuffer[physicalX] &= ~mask;
  }
}

void drawHorizontalLine(
  int8_t x,
  int16_t y,
  uint8_t width,
  bool color = true
) {
  for (uint8_t i = 0; i < width; i++) {
    drawPixel(x + i, y, color);
  }
}

void drawVerticalLine(
  int8_t x,
  int16_t y,
  uint8_t height,
  bool color = true
) {
  for (uint8_t i = 0; i < height; i++) {
    drawPixel(x, y + i, color);
  }
}

void drawRectangle(
  int8_t x,
  int16_t y,
  uint8_t width,
  uint8_t height,
  bool color = true
) {
  if (width == 0 || height == 0) {
    return;
  }

  drawHorizontalLine(x, y, width, color);
  drawHorizontalLine(
    x,
    y + height - 1,
    width,
    color
  );

  drawVerticalLine(x, y, height, color);
  drawVerticalLine(
    x + width - 1,
    y,
    height,
    color
  );
}

void fillRectangle(
  int8_t x,
  int16_t y,
  uint8_t width,
  uint8_t height,
  bool color = true
) {
  for (uint8_t py = 0; py < height; py++) {
    for (uint8_t px = 0; px < width; px++) {
      drawPixel(x + px, y + py, color);
    }
  }
}

// ============================================================
// 文字描画
// ============================================================

bool getGlyphColumn(
  char character,
  uint8_t column,
  uint8_t& value
) {
  for (uint8_t i = 0; i < FONT_COUNT; i++) {
    char storedCharacter =
      (char)pgm_read_byte(
        &FONT[i].character
      );

    if (storedCharacter == character) {
      value =
        pgm_read_byte(
          &FONT[i].columns[column]
        );

      return true;
    }
  }

  value = 0;
  return false;
}

void drawChar(
  int8_t x,
  int16_t y,
  char character,
  uint8_t scale = 1
) {
  for (uint8_t column = 0; column < 5; column++) {
    uint8_t columnData = 0;

    getGlyphColumn(
      character,
      column,
      columnData
    );

    for (uint8_t row = 0; row < 7; row++) {
      if (columnData & (1 << row)) {
        fillRectangle(
          x + column * scale,
          y + row * scale,
          scale,
          scale
        );
      }
    }
  }
}

void drawText(
  int8_t x,
  int16_t y,
  const char* text,
  uint8_t scale = 1
) {
  while (*text) {
    drawChar(
      x,
      y,
      *text,
      scale
    );

    x += 6 * scale;
    text++;
  }
}

uint8_t textWidth(
  const char* text,
  uint8_t scale = 1
) {
  uint8_t length = 0;

  while (*text) {
    length++;
    text++;
  }

  if (length == 0) {
    return 0;
  }

  return length * 6 * scale - scale;
}

void drawCenteredText(
  int16_t y,
  const char* text,
  uint8_t scale = 1
) {
  int8_t x =
    (SCREEN_WIDTH - textWidth(text, scale)) / 2;

  drawText(
    x,
    y,
    text,
    scale
  );
}

void numberToText(
  uint16_t number,
  char* output
) {
  if (number >= 1000) {
    output[0] = '0' + ((number / 1000) % 10);
    output[1] = '0' + ((number / 100) % 10);
    output[2] = '0' + ((number / 10) % 10);
    output[3] = '0' + (number % 10);
    output[4] = '\0';
  } else if (number >= 100) {
    output[0] = '0' + ((number / 100) % 10);
    output[1] = '0' + ((number / 10) % 10);
    output[2] = '0' + (number % 10);
    output[3] = '\0';
  } else if (number >= 10) {
    output[0] = '0' + ((number / 10) % 10);
    output[1] = '0' + (number % 10);
    output[2] = '\0';
  } else {
    output[0] = '0' + number;
    output[1] = '\0';
  }
}

// ============================================================
// 小型ドット絵
// ============================================================

void drawSmallHole(
  int8_t centerX,
  int16_t centerY
) {
  // 穴の上側
  drawHorizontalLine(
    centerX - 6,
    centerY + 4,
    13
  );

  drawHorizontalLine(
    centerX - 8,
    centerY + 5,
    17
  );

  // 穴の内部
  drawHorizontalLine(
    centerX - 6,
    centerY + 6,
    13
  );

  // 地面
  drawHorizontalLine(
    centerX - 9,
    centerY + 7,
    19
  );
}

void drawSmallMole(
  int8_t centerX,
  int16_t centerY
) {
  /*
        ##     ##
       #########
      ###########
      ##  # #  ##
      ####### ###
        #######
  */

  // 耳
  fillRectangle(
    centerX - 6,
    centerY - 6,
    3,
    3
  );

  fillRectangle(
    centerX + 4,
    centerY - 6,
    3,
    3
  );

  // 頭
  fillRectangle(
    centerX - 5,
    centerY - 5,
    11,
    2
  );

  fillRectangle(
    centerX - 7,
    centerY - 3,
    15,
    6
  );

  fillRectangle(
    centerX - 5,
    centerY + 3,
    11,
    2
  );

  // 顔を抜く
  fillRectangle(
    centerX - 5,
    centerY - 2,
    11,
    5,
    false
  );

  // 目
  drawPixel(
    centerX - 3,
    centerY - 1
  );

  drawPixel(
    centerX + 3,
    centerY - 1
  );

  // 鼻
  fillRectangle(
    centerX,
    centerY + 1,
    2,
    1
  );

  // 口
  drawPixel(
    centerX - 1,
    centerY + 2
  );

  drawPixel(
    centerX + 2,
    centerY + 2
  );

  drawPixel(
    centerX,
    centerY + 3
  );

  drawPixel(
    centerX + 1,
    centerY + 3
  );

  drawSmallHole(
    centerX,
    centerY
  );
}

void drawEmptyMolePosition(
  int8_t centerX,
  int16_t centerY
) {
  drawSmallHole(
    centerX,
    centerY
  );
}

void drawHammer(
  int8_t x,
  int16_t y
) {
  fillRectangle(
    x + 6,
    y,
    12,
    5
  );

  fillRectangle(
    x + 3,
    y + 1,
    18,
    3
  );

  fillRectangle(
    x + 10,
    y + 5,
    3,
    15
  );
}

// ============================================================
// LED・ブザー
// ============================================================

void allLedsOff() {
  for (uint8_t i = 0; i < 4; i++) {
    digitalWrite(
      LED_PINS[i],
      LOW
    );
  }
}

void setMoleLed(int8_t moleIndex) {
  allLedsOff();

  if (
    moleIndex >= 0 &&
    moleIndex < 4
  ) {
    uint8_t buttonIndex =
      MOLE_POSITIONS[moleIndex].buttonIndex;

    digitalWrite(
      LED_PINS[buttonIndex],
      HIGH
    );
  }
}

void playHitSound() {
  tone(
    BUZZER_PIN,
    1300,
    35
  );

  delay(15);

  tone(
    BUZZER_PIN,
    1900,
    45
  );
}

void playMissSound() {
  tone(
    BUZZER_PIN,
    220,
    80
  );
}

void playCountdownSound() {
  tone(
    BUZZER_PIN,
    700,
    70
  );
}

void playStartSound() {
  tone(
    BUZZER_PIN,
    900,
    60
  );

  delay(70);

  tone(
    BUZZER_PIN,
    1300,
    80
  );
}

void playGameOverSound() {
  tone(
    BUZZER_PIN,
    700,
    90
  );

  delay(100);

  tone(
    BUZZER_PIN,
    500,
    110
  );

  delay(120);

  tone(
    BUZZER_PIN,
    280,
    220
  );
}

// ============================================================
// 各画面
// ============================================================

void drawTitleScreen() {
  drawCenteredText(
    5,
    "MOLE",
    2
  );

  drawCenteredText(
    23,
    "WHACK",
    1
  );

  drawHammer(
    20,
    39
  );

  drawSmallMole(
    32,
    74
  );

  drawCenteredText(
    99,
    "PRESS",
    1
  );

  drawCenteredText(
    111,
    "BUTTON",
    1
  );
}

void drawCountdownScreen() {
  drawCenteredText(
    22,
    "READY",
    1
  );

  char numberText[2] = {
    (char)('0' + countdownNumber),
    '\0'
  };

  drawCenteredText(
    49,
    numberText,
    3
  );

  drawCenteredText(
    91,
    "WHACK!",
    1
  );
}

uint16_t getRemainingSeconds() {
  uint32_t elapsed =
    millis() - gameStartTime;

  if (elapsed >= GAME_TIME_MS) {
    return 0;
  }

  return
    (GAME_TIME_MS - elapsed + 999) /
    1000;
}

void drawPlayingScreen() {
  char textBuffer[6];

  // 上部スコア
  drawText(
    1,
    1,
    "S:",
    1
  );

  numberToText(
    score,
    textBuffer
  );

  drawText(
    13,
    1,
    textBuffer,
    1
  );

  // 上部残り時間
  drawText(
    39,
    1,
    "T:",
    1
  );

  uint16_t seconds =
    getRemainingSeconds();

  numberToText(
    seconds,
    textBuffer
  );

  uint8_t secondsWidth =
    textWidth(textBuffer);

  drawText(
    SCREEN_WIDTH - secondsWidth - 1,
    1,
    textBuffer,
    1
  );

  drawHorizontalLine(
    0,
    10,
    SCREEN_WIDTH
  );

  // ひし形の接続線
  drawPixel(30, 42);
  drawPixel(29, 43);
  drawPixel(28, 44);
  drawPixel(27, 45);
  drawPixel(26, 46);

  drawPixel(34, 42);
  drawPixel(35, 43);
  drawPixel(36, 44);
  drawPixel(37, 45);
  drawPixel(38, 46);

  drawPixel(26, 72);
  drawPixel(27, 73);
  drawPixel(28, 74);
  drawPixel(29, 75);
  drawPixel(30, 76);

  drawPixel(38, 72);
  drawPixel(37, 73);
  drawPixel(36, 74);
  drawPixel(35, 75);
  drawPixel(34, 76);

  // モグラ4箇所
  for (uint8_t i = 0; i < 4; i++) {
    const MolePosition& position =
      MOLE_POSITIONS[i];

    if (activeMole == i) {
      drawSmallMole(
        position.x,
        position.y
      );
    } else {
      drawEmptyMolePosition(
        position.x,
        position.y
      );
    }

    // 対応色の頭文字
    drawChar(
      position.x - 2,
      position.y + 10,
      position.label,
      1
    );
  }

  drawHorizontalLine(
    0,
    105,
    SCREEN_WIDTH
  );

  drawText(
    1,
    110,
    "MISS:",
    1
  );

  numberToText(
    misses,
    textBuffer
  );

  drawText(
    34,
    110,
    textBuffer,
    1
  );
}

void drawGameOverScreen() {
  char textBuffer[6];

  drawCenteredText(
    7,
    "GAME",
    1
  );

  drawCenteredText(
    20,
    "OVER",
    2
  );

  drawCenteredText(
    48,
    "SCORE",
    1
  );

  numberToText(
    score,
    textBuffer
  );

  drawCenteredText(
    61,
    textBuffer,
    2
  );

  drawCenteredText(
    84,
    "HIGH",
    1
  );

  numberToText(
    highScore,
    textBuffer
  );

  drawCenteredText(
    96,
    textBuffer,
    1
  );

  drawCenteredText(
    108,
    "G AGAIN",
    1
  );

  drawCenteredText(
    119,
    "R TITLE",
    1
  );
}

void renderScreen() {
  for (uint8_t page = 0; page < 8; page++) {
    currentPhysicalPage = page;
    clearPageBuffer();

    switch (gameState) {
      case STATE_TITLE:
        drawTitleScreen();
        break;

      case STATE_COUNTDOWN:
        drawCountdownScreen();
        break;

      case STATE_PLAYING:
        drawPlayingScreen();
        break;

      case STATE_GAMEOVER:
        drawGameOverScreen();
        break;
    }

    oledSendPageBuffer();
  }
}

// ============================================================
// ボタン管理
// ============================================================

void updateButtons() {
  uint32_t now = millis();

  for (uint8_t i = 0; i < 4; i++) {
    bool rawPressed =
      digitalRead(BUTTON_PINS[i]) == LOW;

    if (
      rawPressed !=
      buttonRawPrevious[i]
    ) {
      buttonRawPrevious[i] =
        rawPressed;

      buttonChangeTime[i] = now;
    }

    if (
      now - buttonChangeTime[i] >=
      DEBOUNCE_MS
    ) {
      buttonStable[i] =
        rawPressed;
    }
  }
}

bool buttonPressed(uint8_t index) {
  return
    buttonStable[index] &&
    !buttonPrevious[index];
}

bool anyButtonPressed() {
  for (uint8_t i = 0; i < 4; i++) {
    if (buttonPressed(i)) {
      return true;
    }
  }

  return false;
}

void saveButtonPreviousStates() {
  for (uint8_t i = 0; i < 4; i++) {
    buttonPrevious[i] =
      buttonStable[i];
  }
}

// ============================================================
// ゲーム進行
// ============================================================

uint16_t currentMoleDuration() {
  uint32_t elapsed =
    millis() - gameStartTime;

  if (elapsed > GAME_TIME_MS) {
    elapsed = GAME_TIME_MS;
  }

  uint16_t difference =
    MOLE_TIME_START_MS -
    MOLE_TIME_MIN_MS;

  uint16_t reduction =
    ((uint32_t)difference * elapsed) /
    GAME_TIME_MS;

  return
    MOLE_TIME_START_MS -
    reduction;
}

void scheduleNextMole() {
  activeMole = -1;

  setMoleLed(-1);

  nextMoleTime =
    millis() +
    random(
      NEXT_MOLE_DELAY_MIN_MS,
      NEXT_MOLE_DELAY_MAX_MS + 1
    );
}

void spawnMole() {
  int8_t nextMole;

  do {
    nextMole =
      random(0, 4);
  } while (
    nextMole == lastMole
  );

  activeMole = nextMole;
  lastMole = nextMole;

  moleAppearTime = millis();

  setMoleLed(activeMole);
}

void startCountdown() {
  gameState = STATE_COUNTDOWN;

  score = 0;
  misses = 0;

  activeMole = -1;
  lastMole = -1;

  countdownNumber = 3;
  countdownChangeTime = millis();

  allLedsOff();

  playCountdownSound();
  renderScreen();
}

void startGame() {
  gameState = STATE_PLAYING;

  score = 0;
  misses = 0;

  activeMole = -1;
  lastMole = -1;

  gameStartTime = millis();
  nextMoleTime = millis() + 200;

  allLedsOff();

  playStartSound();
  renderScreen();
}

void finishGame() {
  gameState = STATE_GAMEOVER;

  activeMole = -1;
  allLedsOff();

  if (score > highScore) {
    highScore = score;
  }

  playGameOverSound();
  renderScreen();
}

// ============================================================
// 状態別処理
// ============================================================

void handleTitle() {
  if (anyButtonPressed()) {
    startCountdown();
  }
}

void handleCountdown() {
  uint32_t now = millis();

  if (
    now - countdownChangeTime >=
    700
  ) {
    countdownChangeTime = now;

    if (countdownNumber > 1) {
      countdownNumber--;

      playCountdownSound();
      renderScreen();
    } else {
      startGame();
    }
  }
}

void handlePlaying() {
  uint32_t now = millis();

  if (
    now - gameStartTime >=
    GAME_TIME_MS
  ) {
    finishGame();
    return;
  }

  bool screenChanged = false;

  // モグラ出現
  if (activeMole < 0) {
    if (
      (int32_t)(
        now - nextMoleTime
      ) >= 0
    ) {
      spawnMole();
      screenChanged = true;
    }
  } else {
    // モグラ時間切れ
    if (
      now - moleAppearTime >=
      currentMoleDuration()
    ) {
      misses++;

      playMissSound();
      scheduleNextMole();

      screenChanged = true;
    }
  }

  // ボタン入力判定
  for (uint8_t button = 0; button < 4; button++) {
    if (!buttonPressed(button)) {
      continue;
    }

    if (activeMole >= 0) {
      uint8_t correctButton =
        MOLE_POSITIONS[
          activeMole
        ].buttonIndex;

      if (button == correctButton) {
        score++;

        playHitSound();
        scheduleNextMole();

        screenChanged = true;
      } else {
        if (
          score >=
          WRONG_PRESS_PENALTY
        ) {
          score -=
            WRONG_PRESS_PENALTY;
        }

        misses++;

        playMissSound();
        screenChanged = true;
      }
    } else {
      if (
        score >=
        WRONG_PRESS_PENALTY
      ) {
        score -=
          WRONG_PRESS_PENALTY;
      }

      misses++;

      playMissSound();
      screenChanged = true;
    }
  }

  // 秒表示更新
  static uint16_t previousSeconds = 0xFFFF;

  uint16_t remainingSeconds =
    getRemainingSeconds();

  if (
    remainingSeconds !=
    previousSeconds
  ) {
    previousSeconds =
      remainingSeconds;

    screenChanged = true;
  }

  if (screenChanged) {
    renderScreen();
  }
}

void handleGameOver() {
  // 緑: もう一度
  if (
    buttonPressed(
      BUTTON_GREEN
    )
  ) {
    startCountdown();
    return;
  }

  // 赤: タイトル
  if (
    buttonPressed(
      BUTTON_RED
    )
  ) {
    gameState = STATE_TITLE;

    allLedsOff();
    renderScreen();
  }
}

// ============================================================
// Arduino
// ============================================================

void setup() {
  for (uint8_t i = 0; i < 4; i++) {
    pinMode(
      LED_PINS[i],
      OUTPUT
    );

    digitalWrite(
      LED_PINS[i],
      LOW
    );

    pinMode(
      BUTTON_PINS[i],
      INPUT_PULLUP
    );
  }

  pinMode(
    BUZZER_PIN,
    OUTPUT
  );

  digitalWrite(
    BUZZER_PIN,
    LOW
  );

  Wire.begin();
  Wire.setClock(400000);

  oledInit();
  oledClear();

  randomSeed(
    micros()
  );

  renderScreen();
}

void loop() {
  updateButtons();

  switch (gameState) {
    case STATE_TITLE:
      handleTitle();
      break;

    case STATE_COUNTDOWN:
      handleCountdown();
      break;

    case STATE_PLAYING:
      handlePlaying();
      break;

    case STATE_GAMEOVER:
      handleGameOver();
      break;
  }

  saveButtonPreviousStates();

  delay(2);
}