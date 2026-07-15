#include <Wire.h>
#include "SSD1306Ascii.h"
#include "SSD1306AsciiWire.h"

SSD1306AsciiWire oled;

void setup() {
  Wire.begin();
  Wire.setClock(100000);

  oled.begin(&Adafruit128x64, 0x3C);
  oled.setFont(Adafruit5x7);
  oled.clear();

  oled.println("OLED TEST");
  oled.println("ATtiny1604");
  oled.println();
  oled.println("SSD1306 128x64");
  oled.println("I2C address: 0x3C");
}

void loop() {
}