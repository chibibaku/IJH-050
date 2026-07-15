#include <Arduino.h>
#include <Wire.h>
#include <SSD1306Ascii.h>
#include <SSD1306AsciiWire.h>

// ============================================================
// ハードウェア設定
// ============================================================

constexpr uint8_t OLED_ADDRESS = 0x3C;

// LED
constexpr uint8_t LED_YELLOW = PIN_PA1;
constexpr uint8_t LED_GREEN  = PIN_PA2;
constexpr uint8_t LED_RED    = PIN_PA3;
constexpr uint8_t LED_BLUE   = PIN_PA4;

// ボタン：INPUT_PULLUP、押すとLOW
constexpr uint8_t BUTTON_YELLOW = PIN_PA7;
constexpr uint8_t BUTTON_GREEN  = PIN_PA6;
constexpr uint8_t BUTTON_RED    = PIN_PA5;
constexpr uint8_t BUTTON_BLUE   = PIN_PB3;

// ブザー
constexpr uint8_t BUZZER_PIN = PIN_PB2;

SSD1306AsciiWire oled;

// ============================================================
// 難易度・速度設定
//
// frameIntervalMs:
//   フレーム更新間隔。小さいほど高速。
//
// pixelsPerFrame:
//   1フレームで進むピクセル数。
//   大きいほど高速だが、動きは荒くなる。
//
// scorePerStepIncrease:
//   この点数ごとに1フレームの移動量を1px増加。
//
// scorePerIntervalDecrease:
//   この点数ごとに更新間隔をintervalDecreaseMs短縮。
// ============================================================

struct DifficultySetting {
  uint8_t frameIntervalMs;
  uint8_t minimumFrameIntervalMs;

  uint8_t pixelsPerFrame;
  uint8_t maximumPixelsPerFrame;

  uint8_t scorePerStepIncrease;
  uint8_t scorePerIntervalDecrease;
  uint8_t intervalDecreaseMs;
};

constexpr DifficultySetting DIFFICULTY_SETTINGS[] = {
  // EASY
  {
    30, // 開始フレーム間隔
    24, // 最小フレーム間隔
    2,  // 開始移動量
    3,  // 最大移動量
    12, // 12点ごとに移動量+1
    6,  // 6点ごとに
    1   // 間隔を1ms短縮
  },

  // NORMAL
  {
    28,
    22,
    3,
    4,
    10,
    5,
    1
  },

  // HARD
  {
    26,
    20,
    4,
    6,
    8,
    4,
    1
  }
};

constexpr uint8_t DIFFICULTY_COUNT = 3;

// 青長押し判定
constexpr unsigned long BOOST_HOLD_MS = 160;

// ブースト時は移動量を加算
constexpr uint8_t BOOST_STEP_BONUS = 1;

// ブースト時のフレーム間隔
// 通常の75%
constexpr uint8_t BOOST_INTERVAL_PERCENT = 75;

// ============================================================
// 論理画面
//
// OLED実画面：128×64
// 縦置き論理画面：64×128
// ============================================================

constexpr int16_t SCREEN_WIDTH  = 64;
constexpr int16_t SCREEN_HEIGHT = 128;

constexpr int16_t ROAD_LEFT   = 3;
constexpr int16_t ROAD_RIGHT  = 60;
constexpr int16_t ROAD_CENTER = 32;

constexpr int16_t CAR_WIDTH  = 12;
constexpr int16_t CAR_HEIGHT = 16;

constexpr int16_t LEFT_CAR_X  = 10;
constexpr int16_t RIGHT_CAR_X = 42;

constexpr int16_t PLAYER_Y = 106;

// 中央線
constexpr uint8_t ROAD_DASH_PERIOD = 16;
constexpr uint8_t ROAD_DASH_LENGTH = 8;

// ============================================================
// ゲーム状態
// ============================================================

enum GameState : uint8_t {
  TITLE,
  PLAYING,
  PAUSED,
  GAME_OVER
};

enum Difficulty : uint8_t {
  EASY,
  NORMAL,
  HARD
};

GameState gameState = TITLE;
Difficulty selectedDifficulty = NORMAL;

uint8_t playerLane = 0;
uint8_t enemyLane = 1;

int16_t enemyY = -CAR_HEIGHT;

uint16_t score = 0;
uint16_t highScore = 0;

uint8_t roadOffset = 0;
bool boostActive = false;

unsigned long previousMoveTime = 0;

bool displayDirty = true;

// ============================================================
// ボタン
// ============================================================

struct Button {
  uint8_t pin;

  bool stableState;
  bool previousRawState;

  unsigned long changedAt;
  unsigned long pressedAt;

  bool pressedEvent;
};

Button buttonLeft = {
  BUTTON_YELLOW,
  HIGH,
  HIGH,
  0,
  0,
  false
};

Button buttonUpPause = {
  BUTTON_GREEN,
  HIGH,
  HIGH,
  0,
  0,
  false
};

Button buttonRightConfirm = {
  BUTTON_RED,
  HIGH,
  HIGH,
  0,
  0,
  false
};

Button buttonDownBoost = {
  BUTTON_BLUE,
  HIGH,
  HIGH,
  0,
  0,
  false
};

constexpr unsigned long DEBOUNCE_MS = 18;

void updateButton(Button &button) {
  const bool rawState = digitalRead(button.pin);
  const unsigned long now = millis();

  if (rawState != button.previousRawState) {
    button.previousRawState = rawState;
    button.changedAt = now;
  }

  if (
    rawState != button.stableState &&
    now - button.changedAt >= DEBOUNCE_MS
  ) {
    button.stableState = rawState;

    if (rawState == LOW) {
      button.pressedAt = now;
      button.pressedEvent = true;
    }
  }
}

void updateButtons() {
  updateButton(buttonLeft);
  updateButton(buttonUpPause);
  updateButton(buttonRightConfirm);
  updateButton(buttonDownBoost);
}

bool wasPressed(Button &button) {
  if (!button.pressedEvent) {
    return false;
  }

  button.pressedEvent = false;
  return true;
}

bool isButtonHeld(
  const Button &button,
  unsigned long holdTime
) {
  return (
    button.stableState == LOW &&
    millis() - button.pressedAt >= holdTime
  );
}

// ============================================================
// サウンド
// ============================================================

void playMoveSound() {
  tone(BUZZER_PIN, 950, 18);
}

void playMenuSound() {
  tone(BUZZER_PIN, 720, 24);
}

void playConfirmSound() {
  tone(BUZZER_PIN, 1150, 60);
}

void playScoreSound() {
  tone(BUZZER_PIN, 1500, 30);
}

void playPauseSound() {
  tone(BUZZER_PIN, 700, 45);
}

void playCrashSound() {
  tone(BUZZER_PIN, 180, 300);
}

// ============================================================
// LED
// ============================================================

void updateLEDs() {
  digitalWrite(LED_YELLOW, LOW);
  digitalWrite(LED_GREEN, LOW);
  digitalWrite(LED_RED, LOW);
  digitalWrite(LED_BLUE, LOW);

  switch (gameState) {
    case TITLE:
      digitalWrite(LED_GREEN, HIGH);
      digitalWrite(LED_BLUE, HIGH);
      digitalWrite(LED_RED, HIGH);
      break;

    case PLAYING:
      if (playerLane == 0) {
        digitalWrite(LED_YELLOW, HIGH);
      } else {
        digitalWrite(LED_RED, HIGH);
      }

      if (boostActive) {
        digitalWrite(LED_BLUE, HIGH);
      }
      break;

    case PAUSED:
      digitalWrite(LED_GREEN, HIGH);
      break;

    case GAME_OVER:
      digitalWrite(LED_RED, HIGH);
      break;
  }
}

// ============================================================
// OLED直接通信
// ============================================================

void oledSetPage(uint8_t page) {
  Wire.beginTransmission(OLED_ADDRESS);
  Wire.write(0x00);

  Wire.write(0xB0 | page);
  Wire.write(0x00);
  Wire.write(0x10);

  Wire.endTransmission();
}

void oledSendData(
  const uint8_t *data,
  uint8_t length
) {
  Wire.beginTransmission(OLED_ADDRESS);
  Wire.write(0x40);

  for (uint8_t i = 0; i < length; i++) {
    Wire.write(data[i]);
  }

  Wire.endTransmission();
}

// ============================================================
// 高速ページバッファ
// ============================================================

uint8_t pageBuffer[128];

void clearPageBuffer() {
  memset(pageBuffer, 0, sizeof(pageBuffer));
}

void drawLogicalRect(
  uint8_t page,
  int16_t logicalX,
  int16_t logicalY,
  int16_t width,
  int16_t height
) {
  if (width <= 0 || height <= 0) {
    return;
  }

  if (
    logicalX >= SCREEN_WIDTH ||
    logicalY >= SCREEN_HEIGHT ||
    logicalX + width <= 0 ||
    logicalY + height <= 0
  ) {
    return;
  }

  // 論理座標から物理OLED座標へ90度回転
  int16_t physicalX0 = logicalY;
  int16_t physicalX1 = logicalY + height - 1;

  int16_t physicalY0 = 64 - (logicalX + width);
  int16_t physicalY1 = 63 - logicalX;

  if (physicalX0 < 0) {
    physicalX0 = 0;
  }

  if (physicalX1 > 127) {
    physicalX1 = 127;
  }

  if (physicalY0 < 0) {
    physicalY0 = 0;
  }

  if (physicalY1 > 63) {
    physicalY1 = 63;
  }

  const int16_t pageY0 = page * 8;
  const int16_t pageY1 = pageY0 + 7;

  if (
    physicalY1 < pageY0 ||
    physicalY0 > pageY1
  ) {
    return;
  }

  int16_t clippedY0 = physicalY0;
  int16_t clippedY1 = physicalY1;

  if (clippedY0 < pageY0) {
    clippedY0 = pageY0;
  }

  if (clippedY1 > pageY1) {
    clippedY1 = pageY1;
  }

  uint8_t mask = 0;

  for (int16_t y = clippedY0; y <= clippedY1; y++) {
    mask |= static_cast<uint8_t>(
      1U << (y & 7)
    );
  }

  for (int16_t x = physicalX0; x <= physicalX1; x++) {
    pageBuffer[x] |= mask;
  }
}

// ============================================================
// 3×5フォント
// ============================================================

uint8_t glyphRow(
  char character,
  uint8_t row
) {
  if (row >= 5) {
    return 0;
  }

  switch (character) {
    case 'A': {
      static const uint8_t rows[5] = {
        0b010,
        0b101,
        0b111,
        0b101,
        0b101
      };
      return rows[row];
    }

    case 'B': {
      static const uint8_t rows[5] = {
        0b110,
        0b101,
        0b110,
        0b101,
        0b110
      };
      return rows[row];
    }

    case 'C': {
      static const uint8_t rows[5] = {
        0b111,
        0b100,
        0b100,
        0b100,
        0b111
      };
      return rows[row];
    }

    case 'D': {
      static const uint8_t rows[5] = {
        0b110,
        0b101,
        0b101,
        0b101,
        0b110
      };
      return rows[row];
    }

    case 'E': {
      static const uint8_t rows[5] = {
        0b111,
        0b100,
        0b110,
        0b100,
        0b111
      };
      return rows[row];
    }

    case 'G': {
      static const uint8_t rows[5] = {
        0b111,
        0b100,
        0b101,
        0b101,
        0b111
      };
      return rows[row];
    }

    case 'H': {
      static const uint8_t rows[5] = {
        0b101,
        0b101,
        0b111,
        0b101,
        0b101
      };
      return rows[row];
    }

    case 'L': {
      static const uint8_t rows[5] = {
        0b100,
        0b100,
        0b100,
        0b100,
        0b111
      };
      return rows[row];
    }

    case 'M': {
      static const uint8_t rows[5] = {
        0b101,
        0b111,
        0b111,
        0b101,
        0b101
      };
      return rows[row];
    }

    case 'N': {
      static const uint8_t rows[5] = {
        0b101,
        0b111,
        0b111,
        0b111,
        0b101
      };
      return rows[row];
    }

    case 'O': {
      static const uint8_t rows[5] = {
        0b111,
        0b101,
        0b101,
        0b101,
        0b111
      };
      return rows[row];
    }

    case 'P': {
      static const uint8_t rows[5] = {
        0b110,
        0b101,
        0b110,
        0b100,
        0b100
      };
      return rows[row];
    }

    case 'R': {
      static const uint8_t rows[5] = {
        0b110,
        0b101,
        0b110,
        0b101,
        0b101
      };
      return rows[row];
    }

    case 'S': {
      static const uint8_t rows[5] = {
        0b111,
        0b100,
        0b111,
        0b001,
        0b111
      };
      return rows[row];
    }

    case 'U': {
      static const uint8_t rows[5] = {
        0b101,
        0b101,
        0b101,
        0b101,
        0b111
      };
      return rows[row];
    }

    case 'V': {
      static const uint8_t rows[5] = {
        0b101,
        0b101,
        0b101,
        0b101,
        0b010
      };
      return rows[row];
    }

    case 'Y': {
      static const uint8_t rows[5] = {
        0b101,
        0b101,
        0b010,
        0b010,
        0b010
      };
      return rows[row];
    }

    case '0': {
      static const uint8_t rows[5] = {
        0b111,
        0b101,
        0b101,
        0b101,
        0b111
      };
      return rows[row];
    }

    case '1': {
      static const uint8_t rows[5] = {
        0b010,
        0b110,
        0b010,
        0b010,
        0b111
      };
      return rows[row];
    }

    case '2': {
      static const uint8_t rows[5] = {
        0b110,
        0b001,
        0b111,
        0b100,
        0b111
      };
      return rows[row];
    }

    case '3': {
      static const uint8_t rows[5] = {
        0b110,
        0b001,
        0b111,
        0b001,
        0b110
      };
      return rows[row];
    }

    case '4': {
      static const uint8_t rows[5] = {
        0b101,
        0b101,
        0b111,
        0b001,
        0b001
      };
      return rows[row];
    }

    case '5': {
      static const uint8_t rows[5] = {
        0b111,
        0b100,
        0b111,
        0b001,
        0b110
      };
      return rows[row];
    }

    case '6': {
      static const uint8_t rows[5] = {
        0b011,
        0b100,
        0b111,
        0b101,
        0b111
      };
      return rows[row];
    }

    case '7': {
      static const uint8_t rows[5] = {
        0b111,
        0b001,
        0b010,
        0b010,
        0b010
      };
      return rows[row];
    }

    case '8': {
      static const uint8_t rows[5] = {
        0b111,
        0b101,
        0b111,
        0b101,
        0b111
      };
      return rows[row];
    }

    case '9': {
      static const uint8_t rows[5] = {
        0b111,
        0b101,
        0b111,
        0b001,
        0b110
      };
      return rows[row];
    }

    default:
      return 0;
  }
}

void drawCharacter(
  uint8_t page,
  char character,
  int16_t x,
  int16_t y,
  uint8_t scale
) {
  for (uint8_t row = 0; row < 5; row++) {
    const uint8_t bits = glyphRow(character, row);

    for (uint8_t column = 0; column < 3; column++) {
      if (bits & (1U << (2 - column))) {
        drawLogicalRect(
          page,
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
  uint8_t page,
  const char *text,
  int16_t x,
  int16_t y,
  uint8_t scale
) {
  while (*text != '\0') {
    drawCharacter(
      page,
      *text,
      x,
      y,
      scale
    );

    x += 4 * scale;
    text++;
  }
}

void drawNumber(
  uint8_t page,
  uint16_t value,
  uint8_t digits,
  int16_t x,
  int16_t y,
  uint8_t scale
) {
  char buffer[6];

  if (digits > 5) {
    digits = 5;
  }

  buffer[digits] = '\0';

  for (int8_t i = digits - 1; i >= 0; i--) {
    buffer[i] = static_cast<char>(
      '0' + value % 10
    );

    value /= 10;
  }

  drawText(
    page,
    buffer,
    x,
    y,
    scale
  );
}

// ============================================================
// 車描画
// ============================================================

void drawCar(
  uint8_t page,
  int16_t x,
  int16_t y,
  bool player
) {
  drawLogicalRect(
    page,
    x + 1,
    y,
    2,
    CAR_HEIGHT
  );

  drawLogicalRect(
    page,
    x + CAR_WIDTH - 3,
    y,
    2,
    CAR_HEIGHT
  );

  drawLogicalRect(
    page,
    x + 1,
    y,
    CAR_WIDTH - 2,
    2
  );

  drawLogicalRect(
    page,
    x + 1,
    y + CAR_HEIGHT - 2,
    CAR_WIDTH - 2,
    2
  );

  drawLogicalRect(
    page,
    x + 3,
    y + 3,
    CAR_WIDTH - 6,
    3
  );

  drawLogicalRect(
    page,
    x + 3,
    y + 10,
    CAR_WIDTH - 6,
    3
  );

  if (player) {
    drawLogicalRect(
      page,
      x + 5,
      y + 7,
      2,
      2
    );
  }
}

// ============================================================
// タイトル画面
// ============================================================

void drawSelectionMarker(
  uint8_t page,
  int16_t y
) {
  drawLogicalRect(page, 5, y + 2, 3, 1);
  drawLogicalRect(page, 6, y + 1, 2, 3);
  drawLogicalRect(page, 7, y, 1, 5);
}

void drawTitlePage(uint8_t page) {
  drawLogicalRect(page, 1, 1, 62, 1);
  drawLogicalRect(page, 1, 126, 62, 1);
  drawLogicalRect(page, 1, 1, 1, 126);
  drawLogicalRect(page, 62, 1, 1, 126);

  drawText(page, "RACE", 8, 10, 3);
  drawText(page, "LEVEL", 12, 34, 2);

  constexpr int16_t EASY_Y   = 54;
  constexpr int16_t NORMAL_Y = 72;
  constexpr int16_t HARD_Y   = 90;

  drawText(page, "EASY", 16, EASY_Y, 2);
  drawText(page, "NORMAL", 10, NORMAL_Y, 2);
  drawText(page, "HARD", 16, HARD_Y, 2);

  switch (selectedDifficulty) {
    case EASY:
      drawSelectionMarker(page, EASY_Y + 2);
      break;

    case NORMAL:
      drawSelectionMarker(page, NORMAL_Y + 2);
      break;

    case HARD:
      drawSelectionMarker(page, HARD_Y + 2);
      break;
  }

  drawText(page, "RED", 22, 113, 1);
}

// ============================================================
// ゲーム画面
// ============================================================

void drawRoadPage(uint8_t page) {
  drawLogicalRect(
    page,
    ROAD_LEFT,
    0,
    1,
    SCREEN_HEIGHT
  );

  drawLogicalRect(
    page,
    ROAD_RIGHT,
    0,
    1,
    SCREEN_HEIGHT
  );

  // 下方向へ流れる中央線
  for (
    int16_t y = -ROAD_DASH_PERIOD + roadOffset;
    y < SCREEN_HEIGHT;
    y += ROAD_DASH_PERIOD
  ) {
    drawLogicalRect(
      page,
      ROAD_CENTER - 1,
      y,
      2,
      ROAD_DASH_LENGTH
    );
  }

  // スコア欄
  drawLogicalRect(
    page,
    ROAD_LEFT,
    0,
    ROAD_RIGHT - ROAD_LEFT + 1,
    1
  );

  drawLogicalRect(
    page,
    ROAD_LEFT,
    10,
    ROAD_RIGHT - ROAD_LEFT + 1,
    1
  );

  drawNumber(
    page,
    score % 1000,
    3,
    25,
    3,
    1
  );

  const int16_t playerX =
    playerLane == 0
      ? LEFT_CAR_X
      : RIGHT_CAR_X;

  const int16_t enemyX =
    enemyLane == 0
      ? LEFT_CAR_X
      : RIGHT_CAR_X;

  drawCar(
    page,
    playerX,
    PLAYER_Y,
    true
  );

  drawCar(
    page,
    enemyX,
    enemyY,
    false
  );

  if (gameState == PAUSED) {
    drawLogicalRect(page, 6, 52, 52, 1);
    drawLogicalRect(page, 6, 71, 52, 1);
    drawLogicalRect(page, 6, 52, 1, 20);
    drawLogicalRect(page, 57, 52, 1, 20);

    drawText(page, "PAUSE", 12, 58, 2);
  }
}

// ============================================================
// ゲームオーバー画面
// ============================================================

void drawGameOverPage(uint8_t page) {
  drawLogicalRect(page, 1, 1, 62, 1);
  drawLogicalRect(page, 1, 126, 62, 1);
  drawLogicalRect(page, 1, 1, 1, 126);
  drawLogicalRect(page, 62, 1, 1, 126);

  drawText(page, "GAME", 8, 18, 3);
  drawText(page, "OVER", 8, 38, 3);

  drawText(page, "SCORE", 12, 70, 2);

  drawNumber(
    page,
    score % 1000,
    3,
    20,
    88,
    2
  );

  // 赤でタイトルへ
  drawText(page, "RED", 22, 114, 1);
}

// ============================================================
// 画面構成
// ============================================================

void composePage(uint8_t page) {
  clearPageBuffer();

  switch (gameState) {
    case TITLE:
      drawTitlePage(page);
      break;

    case PLAYING:
    case PAUSED:
      drawRoadPage(page);
      break;

    case GAME_OVER:
      drawGameOverPage(page);
      break;
  }
}

void renderDisplay() {
  for (uint8_t page = 0; page < 8; page++) {
    composePage(page);
    oledSetPage(page);

    uint8_t column = 0;

    while (column < 128) {
      uint8_t length = 30;

      if (column + length > 128) {
        length = 128 - column;
      }

      oledSendData(
        &pageBuffer[column],
        length
      );

      column += length;
    }
  }

  displayDirty = false;
}

// ============================================================
// 現在速度の計算
// ============================================================

uint8_t currentFrameInterval() {
  const DifficultySetting &setting =
    DIFFICULTY_SETTINGS[selectedDifficulty];

  uint8_t interval = setting.frameIntervalMs;

  if (setting.scorePerIntervalDecrease > 0) {
    const uint16_t decreaseSteps =
      score / setting.scorePerIntervalDecrease;

    const uint16_t totalDecrease =
      decreaseSteps * setting.intervalDecreaseMs;

    if (
      totalDecrease >= interval ||
      interval - totalDecrease <
        setting.minimumFrameIntervalMs
    ) {
      interval = setting.minimumFrameIntervalMs;
    } else {
      interval -= totalDecrease;
    }
  }

  if (boostActive) {
    interval =
      static_cast<uint16_t>(interval) *
      BOOST_INTERVAL_PERCENT /
      100;

    if (interval < 10) {
      interval = 10;
    }
  }

  return interval;
}

uint8_t currentMoveStep() {
  const DifficultySetting &setting =
    DIFFICULTY_SETTINGS[selectedDifficulty];

  uint8_t moveStep = setting.pixelsPerFrame;

  if (setting.scorePerStepIncrease > 0) {
    moveStep +=
      score / setting.scorePerStepIncrease;
  }

  if (moveStep > setting.maximumPixelsPerFrame) {
    moveStep = setting.maximumPixelsPerFrame;
  }

  if (boostActive) {
    moveStep += BOOST_STEP_BONUS;
  }

  return moveStep;
}

// ============================================================
// ゲーム処理
// ============================================================

void spawnEnemy() {
  enemyY = -CAR_HEIGHT;
  enemyLane = random(0, 2);
}

void startGame() {
  score = 0;

  playerLane = 0;
  enemyLane = 1;

  enemyY = -CAR_HEIGHT;

  roadOffset = 0;
  boostActive = false;

  previousMoveTime = millis();

  gameState = PLAYING;
  displayDirty = true;

  updateLEDs();
  playConfirmSound();
}

void returnToTitle() {
  gameState = TITLE;

  boostActive = false;
  roadOffset = 0;

  displayDirty = true;

  updateLEDs();
  playMenuSound();
}

// 移動前から移動後までの範囲を使って判定する。
// 1フレームで複数ピクセル進んでも車をすり抜けない。
bool isSweptCollision(
  int16_t previousEnemyY,
  int16_t currentEnemyY
) {
  if (playerLane != enemyLane) {
    return false;
  }

  const int16_t sweptEnemyTop =
    previousEnemyY;

  const int16_t sweptEnemyBottom =
    currentEnemyY + CAR_HEIGHT - 1;

  const int16_t playerTop =
    PLAYER_Y;

  const int16_t playerBottom =
    PLAYER_Y + CAR_HEIGHT - 1;

  return (
    sweptEnemyBottom >= playerTop &&
    sweptEnemyTop <= playerBottom
  );
}

void setGameOver() {
  gameState = GAME_OVER;
  boostActive = false;

  if (score > highScore) {
    highScore = score;
  }

  displayDirty = true;

  updateLEDs();
  playCrashSound();
}

void movePlayerLeft() {
  if (playerLane == 0) {
    return;
  }

  playerLane = 0;
  displayDirty = true;

  updateLEDs();
  playMoveSound();
}

void movePlayerRight() {
  if (playerLane == 1) {
    return;
  }

  playerLane = 1;
  displayDirty = true;

  updateLEDs();
  playMoveSound();
}

void selectPreviousDifficulty() {
  if (selectedDifficulty == EASY) {
    selectedDifficulty = HARD;
  } else {
    selectedDifficulty =
      static_cast<Difficulty>(
        static_cast<uint8_t>(
          selectedDifficulty
        ) - 1
      );
  }

  displayDirty = true;
  playMenuSound();
}

void selectNextDifficulty() {
  selectedDifficulty =
    static_cast<Difficulty>(
      (
        static_cast<uint8_t>(
          selectedDifficulty
        ) + 1
      ) % DIFFICULTY_COUNT
    );

  displayDirty = true;
  playMenuSound();
}

// ============================================================
// 入力処理
// ============================================================

void processInput() {
  const bool leftPressed =
    wasPressed(buttonLeft);

  const bool upPausePressed =
    wasPressed(buttonUpPause);

  const bool rightConfirmPressed =
    wasPressed(buttonRightConfirm);

  const bool downBoostPressed =
    wasPressed(buttonDownBoost);

  switch (gameState) {
    case TITLE:
      boostActive = false;

      // 緑：上
      if (upPausePressed) {
        selectPreviousDifficulty();
      }

      // 青：下
      if (downBoostPressed) {
        selectNextDifficulty();
      }

      // 赤：決定
      if (rightConfirmPressed) {
        startGame();
      }
      break;

    case PLAYING: {
      // 黄：左
      if (leftPressed) {
        movePlayerLeft();
      }

      // 赤：右
      if (rightConfirmPressed) {
        movePlayerRight();
      }

      // 緑：一時停止
      if (upPausePressed) {
        boostActive = false;

        gameState = PAUSED;
        displayDirty = true;

        updateLEDs();
        playPauseSound();
        break;
      }

      // 青長押し：ブースト
      const bool newBoostState =
        isButtonHeld(
          buttonDownBoost,
          BOOST_HOLD_MS
        );

      if (newBoostState != boostActive) {
        boostActive = newBoostState;
        displayDirty = true;

        updateLEDs();
      }

      break;
    }

    case PAUSED:
      boostActive = false;

      // 緑で再開
      if (upPausePressed) {
        gameState = PLAYING;
        previousMoveTime = millis();

        displayDirty = true;

        updateLEDs();
        playPauseSound();
      }
      break;

    case GAME_OVER:
      boostActive = false;

      // 赤でタイトルへ戻る
      if (rightConfirmPressed) {
        returnToTitle();
      }
      break;
  }
}

void updateEnemy() {
  if (gameState != PLAYING) {
    return;
  }

  const unsigned long now = millis();

  const uint8_t frameInterval =
    currentFrameInterval();

  if (
    now - previousMoveTime <
    frameInterval
  ) {
    return;
  }

  previousMoveTime += frameInterval;

  const uint8_t moveStep =
    currentMoveStep();

  const int16_t previousEnemyY =
    enemyY;

  enemyY += moveStep;

  roadOffset =
    (
      roadOffset +
      moveStep
    ) % ROAD_DASH_PERIOD;

  displayDirty = true;

  if (
    isSweptCollision(
      previousEnemyY,
      enemyY
    )
  ) {
    setGameOver();
    return;
  }

  if (enemyY >= SCREEN_HEIGHT) {
    score++;

    spawnEnemy();
    playScoreSound();

    displayDirty = true;
  }
}

// ============================================================
// 初期化
// ============================================================

void setupPins() {
  pinMode(LED_YELLOW, OUTPUT);
  pinMode(LED_GREEN, OUTPUT);
  pinMode(LED_RED, OUTPUT);
  pinMode(LED_BLUE, OUTPUT);

  pinMode(BUTTON_YELLOW, INPUT_PULLUP);
  pinMode(BUTTON_GREEN, INPUT_PULLUP);
  pinMode(BUTTON_RED, INPUT_PULLUP);
  pinMode(BUTTON_BLUE, INPUT_PULLUP);

  pinMode(BUZZER_PIN, OUTPUT);

  digitalWrite(LED_YELLOW, LOW);
  digitalWrite(LED_GREEN, LOW);
  digitalWrite(LED_RED, LOW);
  digitalWrite(LED_BLUE, LOW);
  digitalWrite(BUZZER_PIN, LOW);
}

void setupOLED() {
  Wire.begin();

  Wire.setClock(100000);

  oled.begin(
    &Adafruit128x64,
    OLED_ADDRESS
  );

  oled.clear();

  Wire.setClock(400000);
}

void setup() {
  setupPins();
  setupOLED();

  randomSeed(micros());

  selectedDifficulty = NORMAL;

  updateLEDs();
  renderDisplay();
}

// ============================================================
// メインループ
// ============================================================

void loop() {
  updateButtons();
  processInput();
  updateEnemy();

  if (displayDirty) {
    renderDisplay();
  }
}