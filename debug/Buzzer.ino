const uint8_t buzzerPin = PIN_PB2;

void setup() {
  pinMode(buzzerPin, OUTPUT);
}

void loop() {
  tone(buzzerPin, 262, 300);  // ド
  delay(500);

  tone(buzzerPin, 330, 300);  // ミ
  delay(500);

  tone(buzzerPin, 392, 300);  // ソ
  delay(500);

  tone(buzzerPin, 523, 500);  // 高いド
  delay(1000);
}