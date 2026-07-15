/*
  ATtiny1604 OLED Maze Time Attack
  --------------------------------
  OLED    : SSD1306 128x64 I2C
  Library : SSD1306Ascii
  I2C     : Wire / SSD1306AsciiWire

  Game controls:
    RED    = UP
    BLUE   = RIGHT
    GREEN  = LEFT
    YELLOW = DOWN

  Result screen:
    RED   = New maze
    GREEN = Return to title

  Long press:
    Initial movement immediately
    Repeat begins after 350 ms
    Repeats every 110 ms
*/

#include <Arduino.h>
#include <Wire.h>
#include <SSD1306Ascii.h>
#include <SSD1306AsciiWire.h>
#include <fonts/System5x7.h>

// ============================================================
// Hardware
// ============================================================

constexpr uint8_t OLED_ADDRESS = 0x3C;

// Buttons: active LOW
constexpr uint8_t BUTTON_YELLOW = PIN_PA7;
constexpr uint8_t BUTTON_GREEN  = PIN_PA6;
constexpr uint8_t BUTTON_RED    = PIN_PA5;
constexpr uint8_t BUTTON_BLUE   = PIN_PB3;

// LEDs
constexpr uint8_t LED_YELLOW = PIN_PA1;
constexpr uint8_t LED_GREEN  = PIN_PA2;
constexpr uint8_t LED_RED    = PIN_PA3;
constexpr uint8_t LED_BLUE   = PIN_PA4;

// Buzzer
constexpr uint8_t BUZZER_PIN = PIN_PB2;

SSD1306AsciiWire oled;

// ============================================================
// Maze layout
// ============================================================

constexpr uint8_t MAZE_COLS = 17;
constexpr uint8_t MAZE_ROWS = 7;
constexpr uint8_t CELL_SIZE = 7;

constexpr uint8_t MAZE_X = 4;
constexpr uint8_t MAZE_Y = 14;

constexpr uint8_t CELL_COUNT =
  MAZE_COLS * MAZE_ROWS;

constexpr uint8_t PACKED_CELL_BYTES =
  (CELL_COUNT + 1) / 2;

// Wall bits
constexpr uint8_t WALL_NORTH = 0x01;
constexpr uint8_t WALL_EAST  = 0x02;
constexpr uint8_t WALL_SOUTH = 0x04;
constexpr uint8_t WALL_WEST  = 0x08;

// Directions
constexpr uint8_t DIR_NORTH = 0;
constexpr uint8_t DIR_EAST  = 1;
constexpr uint8_t DIR_SOUTH = 2;
constexpr uint8_t DIR_WEST  = 3;

// Parent markers
constexpr uint8_t PARENT_START     = 4;
constexpr uint8_t PARENT_UNVISITED = 15;

uint8_t mazeWalls[PACKED_CELL_BYTES];
uint8_t mazeParent[PACKED_CELL_BYTES];

// ============================================================
// Game state
// ============================================================

enum GameState : uint8_t {
  STATE_TITLE,
  STATE_GENERATING,
  STATE_PLAYING,
  STATE_FINISHED
};

GameState gameState = STATE_TITLE;

uint8_t playerX = 0;
uint8_t playerY = 0;

uint32_t gameStartMillis = 0;
uint32_t finishTimeMillis = 0;

uint32_t lastDisplayedTenths = UINT32_MAX;

// ============================================================
// Button handling
// ============================================================

constexpr uint16_t DEBOUNCE_MS = 22;

// 長押しを開始するまでの時間
constexpr uint16_t BUTTON_REPEAT_DELAY_MS = 350;

// 長押し中の移動間隔
constexpr uint16_t BUTTON_REPEAT_INTERVAL_MS = 110;

struct ButtonState {
  uint8_t pin;

  bool stablePressed;
  bool lastRawPressed;

  uint32_t lastChangeMillis;
  uint32_t pressedStartMillis;
  uint32_t lastRepeatMillis;

  bool pressEvent;
  bool repeatEvent;
};

ButtonState buttonUp = {
  BUTTON_RED,
  false,
  false,
  0,
  0,
  0,
  false,
  false
};

ButtonState buttonRight = {
  BUTTON_BLUE,
  false,
  false,
  0,
  0,
  0,
  false,
  false
};

ButtonState buttonLeft = {
  BUTTON_GREEN,
  false,
  false,
  0,
  0,
  0,
  false,
  false
};

ButtonState buttonDown = {
  BUTTON_YELLOW,
  false,
  false,
  0,
  0,
  0,
  false,
  false
};

// ============================================================
// Packed array helpers
// ============================================================

uint8_t packedGet(
  const uint8_t *array,
  uint8_t index
) {
  uint8_t value = array[index >> 1];

  if (index & 1) {
    return value >> 4;
  }

  return value & 0x0F;
}

void packedSet(
  uint8_t *array,
  uint8_t index,
  uint8_t value
) {
  uint8_t &target = array[index >> 1];

  value &= 0x0F;

  if (index & 1) {
    target =
      (target & 0x0F) |
      (value << 4);
  } else {
    target =
      (target & 0xF0) |
      value;
  }
}

uint8_t getWalls(uint8_t cell) {
  return packedGet(
    mazeWalls,
    cell
  );
}

void setWalls(
  uint8_t cell,
  uint8_t walls
) {
  packedSet(
    mazeWalls,
    cell,
    walls
  );
}

uint8_t getParent(uint8_t cell) {
  return packedGet(
    mazeParent,
    cell
  );
}

void setParent(
  uint8_t cell,
  uint8_t direction
) {
  packedSet(
    mazeParent,
    cell,
    direction
  );
}

// ============================================================
// Maze coordinate helpers
// ============================================================

uint8_t cellIndex(
  uint8_t x,
  uint8_t y
) {
  return y * MAZE_COLS + x;
}

uint8_t oppositeDirection(
  uint8_t direction
) {
  return (direction + 2) & 0x03;
}

uint8_t directionWall(
  uint8_t direction
) {
  return 1 << direction;
}

bool neighborExists(
  uint8_t x,
  uint8_t y,
  uint8_t direction
) {
  switch (direction) {
    case DIR_NORTH:
      return y > 0;

    case DIR_EAST:
      return x + 1 < MAZE_COLS;

    case DIR_SOUTH:
      return y + 1 < MAZE_ROWS;

    case DIR_WEST:
      return x > 0;
  }

  return false;
}

void moveCoordinate(
  uint8_t &x,
  uint8_t &y,
  uint8_t direction
) {
  switch (direction) {
    case DIR_NORTH:
      --y;
      break;

    case DIR_EAST:
      ++x;
      break;

    case DIR_SOUTH:
      ++y;
      break;

    case DIR_WEST:
      --x;
      break;
  }
}

uint8_t neighborCell(
  uint8_t x,
  uint8_t y,
  uint8_t direction
) {
  moveCoordinate(
    x,
    y,
    direction
  );

  return cellIndex(
    x,
    y
  );
}

// ============================================================
// LEDs and sound
// ============================================================

void allLedsOff() {
  digitalWrite(
    LED_YELLOW,
    LOW
  );

  digitalWrite(
    LED_GREEN,
    LOW
  );

  digitalWrite(
    LED_RED,
    LOW
  );

  digitalWrite(
    LED_BLUE,
    LOW
  );
}

void movementSound() {
  tone(
    BUZZER_PIN,
    1100,
    16
  );
}

void blockedSound() {
  tone(
    BUZZER_PIN,
    180,
    30
  );
}

void startSound() {
  tone(
    BUZZER_PIN,
    700,
    40
  );

  delay(50);

  tone(
    BUZZER_PIN,
    1000,
    45
  );
}

void clearSound() {
  tone(
    BUZZER_PIN,
    900,
    65
  );

  delay(75);

  tone(
    BUZZER_PIN,
    1250,
    65
  );

  delay(75);

  tone(
    BUZZER_PIN,
    1700,
    120
  );
}

void indicateDirection(
  uint8_t direction
) {
  allLedsOff();

  switch (direction) {
    case DIR_NORTH:
      digitalWrite(
        LED_RED,
        HIGH
      );
      break;

    case DIR_EAST:
      digitalWrite(
        LED_BLUE,
        HIGH
      );
      break;

    case DIR_SOUTH:
      digitalWrite(
        LED_YELLOW,
        HIGH
      );
      break;

    case DIR_WEST:
      digitalWrite(
        LED_GREEN,
        HIGH
      );
      break;
  }
}

// ============================================================
// Button update
// ============================================================

void updateButton(
  ButtonState &button
) {
  uint32_t now = millis();

  bool rawPressed =
    digitalRead(button.pin) == LOW;

  button.pressEvent = false;
  button.repeatEvent = false;

  // 生の入力が変わったらデバウンス開始
  if (
    rawPressed !=
    button.lastRawPressed
  ) {
    button.lastRawPressed =
      rawPressed;

    button.lastChangeMillis =
      now;
  }

  // 一定時間入力が安定したら状態確定
  if (
    rawPressed !=
    button.stablePressed &&
    now -
    button.lastChangeMillis >=
    DEBOUNCE_MS
  ) {
    button.stablePressed =
      rawPressed;

    if (button.stablePressed) {
      // 押した瞬間
      button.pressEvent = true;

      button.pressedStartMillis =
        now;

      button.lastRepeatMillis =
        now;
    }
  }

  // 長押しリピート
  if (button.stablePressed) {
    uint32_t heldTime =
      now -
      button.pressedStartMillis;

    if (
      heldTime >=
      BUTTON_REPEAT_DELAY_MS &&
      now -
      button.lastRepeatMillis >=
      BUTTON_REPEAT_INTERVAL_MS
    ) {
      button.repeatEvent = true;

      button.lastRepeatMillis =
        now;
    }
  }
}

void updateButtons() {
  updateButton(buttonUp);
  updateButton(buttonRight);
  updateButton(buttonLeft);
  updateButton(buttonDown);
}

bool buttonTriggered(
  const ButtonState &button
) {
  return
    button.pressEvent ||
    button.repeatEvent;
}

bool anyButtonPressed() {
  return
    buttonUp.stablePressed ||
    buttonRight.stablePressed ||
    buttonLeft.stablePressed ||
    buttonDown.stablePressed;
}

void clearButtonEvents() {
  buttonUp.pressEvent = false;
  buttonUp.repeatEvent = false;

  buttonRight.pressEvent = false;
  buttonRight.repeatEvent = false;

  buttonLeft.pressEvent = false;
  buttonLeft.repeatEvent = false;

  buttonDown.pressEvent = false;
  buttonDown.repeatEvent = false;
}

// ============================================================
// Maze generation
// ============================================================

void initializeMazeArrays() {
  memset(
    mazeWalls,
    0xFF,
    sizeof(mazeWalls)
  );

  memset(
    mazeParent,
    0xFF,
    sizeof(mazeParent)
  );
}

void removeWallBetween(
  uint8_t currentCell,
  uint8_t nextCell,
  uint8_t direction
) {
  uint8_t currentWalls =
    getWalls(currentCell);

  uint8_t nextWalls =
    getWalls(nextCell);

  currentWalls &=
    ~directionWall(direction);

  nextWalls &=
    ~directionWall(
      oppositeDirection(direction)
    );

  setWalls(
    currentCell,
    currentWalls
  );

  setWalls(
    nextCell,
    nextWalls
  );
}

void generateMaze() {
  initializeMazeArrays();

  uint8_t currentX = 0;
  uint8_t currentY = 0;
  uint8_t currentCell = 0;

  uint8_t visitedCount = 1;

  setParent(
    0,
    PARENT_START
  );

  while (
    visitedCount <
    CELL_COUNT
  ) {
    uint8_t availableDirections[4];
    uint8_t availableCount = 0;

    for (
      uint8_t direction = 0;
      direction < 4;
      ++direction
    ) {
      if (
        !neighborExists(
          currentX,
          currentY,
          direction
        )
      ) {
        continue;
      }

      uint8_t nextCell =
        neighborCell(
          currentX,
          currentY,
          direction
        );

      if (
        getParent(nextCell) ==
        PARENT_UNVISITED
      ) {
        availableDirections[
          availableCount
        ] = direction;

        ++availableCount;
      }
    }

    if (availableCount > 0) {
      uint8_t direction =
        availableDirections[
          random(availableCount)
        ];

      uint8_t nextX =
        currentX;

      uint8_t nextY =
        currentY;

      moveCoordinate(
        nextX,
        nextY,
        direction
      );

      uint8_t nextCell =
        cellIndex(
          nextX,
          nextY
        );

      removeWallBetween(
        currentCell,
        nextCell,
        direction
      );

      setParent(
        nextCell,
        oppositeDirection(direction)
      );

      currentX = nextX;
      currentY = nextY;
      currentCell = nextCell;

      ++visitedCount;
    } else {
      uint8_t parentDirection =
        getParent(currentCell);

      if (
        parentDirection <=
        DIR_WEST
      ) {
        moveCoordinate(
          currentX,
          currentY,
          parentDirection
        );

        currentCell =
          cellIndex(
            currentX,
            currentY
          );
      }
    }
  }
}

// ============================================================
// OLED pixel generation
// ============================================================

bool isWallPixel(
  uint8_t screenX,
  uint8_t screenY
) {
  if (
    screenX < MAZE_X ||
    screenY < MAZE_Y
  ) {
    return false;
  }

  uint8_t relativeX =
    screenX - MAZE_X;

  uint8_t relativeY =
    screenY - MAZE_Y;

  constexpr uint8_t MAZE_PIXEL_WIDTH =
    MAZE_COLS * CELL_SIZE;

  constexpr uint8_t MAZE_PIXEL_HEIGHT =
    MAZE_ROWS * CELL_SIZE;

  if (
    relativeX >
    MAZE_PIXEL_WIDTH ||
    relativeY >
    MAZE_PIXEL_HEIGHT
  ) {
    return false;
  }

  // 右端
  if (
    relativeX ==
    MAZE_PIXEL_WIDTH
  ) {
    return true;
  }

  // 下端
  if (
    relativeY ==
    MAZE_PIXEL_HEIGHT
  ) {
    return true;
  }

  uint8_t cellX =
    relativeX / CELL_SIZE;

  uint8_t cellY =
    relativeY / CELL_SIZE;

  uint8_t insideX =
    relativeX % CELL_SIZE;

  uint8_t insideY =
    relativeY % CELL_SIZE;

  if (
    cellX >= MAZE_COLS ||
    cellY >= MAZE_ROWS
  ) {
    return false;
  }

  uint8_t walls =
    getWalls(
      cellIndex(
        cellX,
        cellY
      )
    );

  if (
    insideY == 0 &&
    (walls & WALL_NORTH)
  ) {
    return true;
  }

  if (
    insideX == 0 &&
    (walls & WALL_WEST)
  ) {
    return true;
  }

  return false;
}

bool isPlayerPixel(
  uint8_t screenX,
  uint8_t screenY
) {
  uint8_t centerX =
    MAZE_X +
    playerX * CELL_SIZE +
    CELL_SIZE / 2;

  uint8_t centerY =
    MAZE_Y +
    playerY * CELL_SIZE +
    CELL_SIZE / 2;

  int8_t dx =
    (int8_t)screenX -
    centerX;

  int8_t dy =
    (int8_t)screenY -
    centerY;

  return
    abs(dx) <= 1 &&
    abs(dy) <= 1;
}

bool isGoalPixel(
  uint8_t screenX,
  uint8_t screenY
) {
  uint8_t centerX =
    MAZE_X +
    (MAZE_COLS - 1) *
    CELL_SIZE +
    CELL_SIZE / 2;

  uint8_t centerY =
    MAZE_Y +
    (MAZE_ROWS - 1) *
    CELL_SIZE +
    CELL_SIZE / 2;

  int8_t dx =
    (int8_t)screenX -
    centerX;

  int8_t dy =
    (int8_t)screenY -
    centerY;

  return
    abs(dx) + abs(dy) == 2 ||
    (dx == 0 && dy == 0);
}

bool mazePixelAt(
  uint8_t x,
  uint8_t y
) {
  if (
    isPlayerPixel(x, y)
  ) {
    return true;
  }

  if (
    isGoalPixel(x, y)
  ) {
    return true;
  }

  return isWallPixel(x, y);
}

void drawMaze() {
  for (
    uint8_t page = 1;
    page < 8;
    ++page
  ) {
    oled.setCursor(
      0,
      page
    );

    uint8_t pageTopY =
      page * 8;

    for (
      uint8_t x = 0;
      x < 128;
      ++x
    ) {
      uint8_t columnByte = 0;

      for (
        uint8_t bit = 0;
        bit < 8;
        ++bit
      ) {
        uint8_t y =
          pageTopY + bit;

        if (
          mazePixelAt(x, y)
        ) {
          columnByte |=
            1 << bit;
        }
      }

      oled.ssd1306WriteRam(
        columnByte
      );
    }
  }
}

// ============================================================
// Timer
// ============================================================

void drawTimer(
  uint32_t elapsedMillis,
  bool forceDraw
) {
  uint32_t totalTenths =
    elapsedMillis / 100;

  if (
    !forceDraw &&
    totalTenths ==
    lastDisplayedTenths
  ) {
    return;
  }

  lastDisplayedTenths =
    totalTenths;

  uint32_t seconds =
    totalTenths / 10;

  uint8_t tenths =
    totalTenths % 10;

  if (seconds > 999) {
    seconds = 999;
    tenths = 9;
  }

  char line[22];

  for (
    uint8_t i = 0;
    i < 21;
    ++i
  ) {
    line[i] = ' ';
  }

  line[21] = '\0';

  char timeText[16];

  snprintf(
    timeText,
    sizeof(timeText),
    "TIME %3lu.%us",
    (unsigned long)seconds,
    tenths
  );

  for (
    uint8_t i = 0;
    timeText[i] != '\0' &&
    i < 21;
    ++i
  ) {
    line[i] =
      timeText[i];
  }

  oled.setCursor(
    0,
    0
  );

  oled.print(line);
}

// ============================================================
// Screens
// ============================================================

void drawTitleScreen() {
  oled.clear();
  oled.setFont(System5x7);

  oled.setCursor(
    13,
    0
  );

  oled.print(
    F("MAZE TIME ATTACK")
  );

  oled.setCursor(
    22,
    2
  );

  oled.print(
    F("RED: START")
  );

  oled.setCursor(
    7,
    4
  );

  oled.print(
    F("RED UP  BLUE RIGHT")
  );

  oled.setCursor(
    1,
    6
  );

  oled.print(
    F("GREEN LEFT YELLOW DOWN")
  );
}

void drawGeneratingScreen() {
  oled.clear();
  oled.setFont(System5x7);

  oled.setCursor(
    25,
    2
  );

  oled.print(
    F("GENERATING")
  );

  oled.setCursor(
    46,
    4
  );

  oled.print(
    F("MAZE")
  );
}

void drawFinishedScreen() {
  oled.clear();
  oled.setFont(System5x7);

  oled.setCursor(
    43,
    0
  );

  oled.print(
    F("CLEAR!")
  );

  oled.setCursor(
    21,
    2
  );

  oled.print(
    F("YOUR TIME")
  );

  uint32_t totalHundredths =
    finishTimeMillis / 10;

  uint32_t seconds =
    totalHundredths / 100;

  uint8_t hundredths =
    totalHundredths % 100;

  oled.setCursor(
    30,
    4
  );

  oled.print(seconds);
  oled.print('.');

  if (
    hundredths < 10
  ) {
    oled.print('0');
  }

  oled.print(hundredths);

  oled.print(
    F(" sec")
  );

  oled.setCursor(
    4,
    6
  );

  oled.print(
    F("RED:NEW GREEN:TITLE")
  );
}

// ============================================================
// Game logic
// ============================================================

void startNewGame() {
  gameState =
    STATE_GENERATING;

  drawGeneratingScreen();

  allLedsOff();

  digitalWrite(
    LED_RED,
    HIGH
  );

  randomSeed(
    micros() ^
    ((uint32_t)millis() << 8)
  );

  generateMaze();

  playerX = 0;
  playerY = 0;

  oled.clear();

  lastDisplayedTenths =
    UINT32_MAX;

  drawMaze();
  drawTimer(0, true);

  gameStartMillis =
    millis();

  allLedsOff();
  startSound();

  gameState =
    STATE_PLAYING;
}

bool canMove(
  uint8_t direction
) {
  uint8_t walls =
    getWalls(
      cellIndex(
        playerX,
        playerY
      )
    );

  return
    (walls &
    directionWall(direction)) ==
    0;
}

bool tryMovePlayer(
  uint8_t direction,
  bool playBlockedSound
) {
  indicateDirection(direction);

  if (
    !canMove(direction)
  ) {
    if (playBlockedSound) {
      blockedSound();
    }

    return false;
  }

  moveCoordinate(
    playerX,
    playerY,
    direction
  );

  movementSound();
  drawMaze();

  if (
    playerX ==
    MAZE_COLS - 1 &&
    playerY ==
    MAZE_ROWS - 1
  ) {
    finishTimeMillis =
      millis() -
      gameStartMillis;

    gameState =
      STATE_FINISHED;

    digitalWrite(
      LED_GREEN,
      HIGH
    );

    digitalWrite(
      LED_YELLOW,
      HIGH
    );

    digitalWrite(
      LED_RED,
      HIGH
    );

    digitalWrite(
      LED_BLUE,
      HIGH
    );

    clearSound();
    drawFinishedScreen();
  }

  return true;
}

void handleTitle() {
  // タイトルでは長押しリピート不要
  if (
    buttonUp.pressEvent
  ) {
    startNewGame();
  }
}

void handlePlaying() {
  drawTimer(
    millis() -
    gameStartMillis,
    false
  );

  // 押した瞬間は壁音を鳴らす。
  // 長押しリピート中は壁音を鳴らさない。
  if (
    buttonTriggered(buttonUp)
  ) {
    tryMovePlayer(
      DIR_NORTH,
      buttonUp.pressEvent
    );
  } else if (
    buttonTriggered(buttonRight)
  ) {
    tryMovePlayer(
      DIR_EAST,
      buttonRight.pressEvent
    );
  } else if (
    buttonTriggered(buttonLeft)
  ) {
    tryMovePlayer(
      DIR_WEST,
      buttonLeft.pressEvent
    );
  } else if (
    buttonTriggered(buttonDown)
  ) {
    tryMovePlayer(
      DIR_SOUTH,
      buttonDown.pressEvent
    );
  }

  if (
    !anyButtonPressed()
  ) {
    allLedsOff();
  }
}

void handleFinished() {
  // 結果画面は誤操作防止のため
  // 長押しリピートでは反応させない。

  // RED = new maze
  if (
    buttonUp.pressEvent
  ) {
    startNewGame();
    return;
  }

  // GREEN = title
  if (
    buttonLeft.pressEvent
  ) {
    allLedsOff();

    gameState =
      STATE_TITLE;

    drawTitleScreen();
  }
}

// ============================================================
// Arduino
// ============================================================

void setup() {
  pinMode(
    BUTTON_YELLOW,
    INPUT_PULLUP
  );

  pinMode(
    BUTTON_GREEN,
    INPUT_PULLUP
  );

  pinMode(
    BUTTON_RED,
    INPUT_PULLUP
  );

  pinMode(
    BUTTON_BLUE,
    INPUT_PULLUP
  );

  pinMode(
    LED_YELLOW,
    OUTPUT
  );

  pinMode(
    LED_GREEN,
    OUTPUT
  );

  pinMode(
    LED_RED,
    OUTPUT
  );

  pinMode(
    LED_BLUE,
    OUTPUT
  );

  pinMode(
    BUZZER_PIN,
    OUTPUT
  );

  allLedsOff();

  Wire.begin();

  oled.begin(
    &Adafruit128x64,
    OLED_ADDRESS
  );

  oled.setFont(
    System5x7
  );

  oled.clear();

  drawTitleScreen();
}

void loop() {
  updateButtons();

  switch (gameState) {
    case STATE_TITLE:
      handleTitle();
      break;

    case STATE_GENERATING:
      break;

    case STATE_PLAYING:
      handlePlaying();
      break;

    case STATE_FINISHED:
      handleFinished();
      break;
  }

  clearButtonEvents();
}