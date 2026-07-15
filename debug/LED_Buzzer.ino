const uint8_t ledPins[4] = {
  PIN_PA1,  // 黄色
  PIN_PA2,  // 緑
  PIN_PA3,  // 赤
  PIN_PA4   // 青
};

const uint8_t btnPins[4] = {
  PIN_PA7,  // Button 1
  PIN_PA6,  // Button 2
  PIN_PA5,  // Button 3
  PIN_PB3   // Button 4
};

void setup() {
  for (uint8_t i = 0; i < 4; i++) {
    pinMode(ledPins[i], OUTPUT);
    digitalWrite(ledPins[i], LOW);

    // ボタンとGNDを接続するプルアップ構成
    pinMode(btnPins[i], INPUT_PULLUP);
  }
}

void loop() {
  for (uint8_t i = 0; i < 4; i++) {
    // 押されるとLOW
    bool pressed = digitalRead(btnPins[i]) == LOW;

    digitalWrite(ledPins[i], pressed ? HIGH : LOW);
  }
}