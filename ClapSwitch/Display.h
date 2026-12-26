/*
  Display - shows ON or OFF in big letters on a small I2C OLED.
  In TUNING_MODE it shows the tuning numbers and a live graph instead.
  You shouldn't need to change anything here. Settings are in ClapSwitch.ino.

  For 0.96" (128x64) and 0.91" (128x32) SSD1306 screens. Uses only Wire, which is
  part of the ESP32 core. Drawing runs on the ESP32's second core, so it never
  slows down the microphone.
*/
#pragma once
#include <Wire.h>

const int SCREEN_WIDTH = 128;
const int GRAPH_TOP    = (OLED_HEIGHT == 64) ? 49 : 17;  // Text goes above, graph below
const int GRAPH_MAX    = 2600;                           // Level at the top of the graph

// Written by the main sketch, read by the drawing task
volatile int  shownLevel[SCREEN_WIDTH];  // Recent levels, one per graph column
volatile int  shownNext = 0;             // Oldest column, replaced next
volatile int  shownThreshold = 0;
volatile bool shownLamp = false;

uint8_t screen[SCREEN_WIDTH * OLED_HEIGHT / 8];  // One bit per pixel

// 5x7 letters: 0-9 then A-Z
const uint8_t FONT[36][5] = {
  {0x3E,0x51,0x49,0x45,0x3E}, {0x00,0x42,0x7F,0x40,0x00}, {0x42,0x61,0x51,0x49,0x46},
  {0x21,0x41,0x45,0x4B,0x31}, {0x18,0x14,0x12,0x7F,0x10}, {0x27,0x45,0x45,0x45,0x39},
  {0x3C,0x4A,0x49,0x49,0x30}, {0x01,0x71,0x09,0x05,0x03}, {0x36,0x49,0x49,0x49,0x36},
  {0x06,0x49,0x49,0x29,0x1E},
  {0x7E,0x11,0x11,0x11,0x7E}, {0x7F,0x49,0x49,0x49,0x36}, {0x3E,0x41,0x41,0x41,0x22},
  {0x7F,0x41,0x41,0x22,0x1C}, {0x7F,0x49,0x49,0x49,0x41}, {0x7F,0x09,0x09,0x09,0x01},
  {0x3E,0x41,0x49,0x49,0x7A}, {0x7F,0x08,0x08,0x08,0x7F}, {0x00,0x41,0x7F,0x41,0x00},
  {0x20,0x40,0x41,0x3F,0x01}, {0x7F,0x08,0x14,0x22,0x41}, {0x7F,0x40,0x40,0x40,0x40},
  {0x7F,0x02,0x0C,0x02,0x7F}, {0x7F,0x04,0x08,0x10,0x7F}, {0x3E,0x41,0x41,0x41,0x3E},
  {0x7F,0x09,0x09,0x09,0x06}, {0x3E,0x41,0x51,0x21,0x5E}, {0x7F,0x09,0x19,0x29,0x46},
  {0x46,0x49,0x49,0x49,0x31}, {0x01,0x01,0x7F,0x01,0x01}, {0x3F,0x40,0x40,0x40,0x3F},
  {0x1F,0x20,0x40,0x20,0x1F}, {0x3F,0x40,0x38,0x40,0x3F}, {0x63,0x14,0x08,0x14,0x63},
  {0x07,0x08,0x70,0x08,0x07}, {0x61,0x51,0x49,0x45,0x43}
};

// Returns true if the screen answered
bool sendCommands(const uint8_t *commands, int count) {
  Wire.beginTransmission(OLED_ADDRESS);
  Wire.write(0x00);  // "Commands follow"
  Wire.write(commands, count);
  return Wire.endTransmission() == 0;
}

bool startScreen() {
  const uint8_t commands[] = {
    0xAE,                                            // Off while setting up
    0xD5, 0x80, 0xD3, 0x00, 0x40, 0x8D, 0x14,        // Timing, position, built-in power
    0xA8, OLED_HEIGHT - 1,                           // Number of rows
    0xDA, (OLED_HEIGHT == 64) ? 0x12 : 0x02,         // Row wiring
    0x20, 0x00, 0xA1, 0xC8,                          // Drawing direction
    0x81, 0xCF, 0xD9, 0xF1, 0xDB, 0x40, 0xA4, 0xA6,  // Brightness
    0xAF                                             // On
  };
  return sendCommands(commands, sizeof(commands));
}

bool sendScreen() {
  const uint8_t wholeScreen[] = {0x21, 0, SCREEN_WIDTH - 1, 0x22, 0, OLED_HEIGHT / 8 - 1};
  if (!sendCommands(wholeScreen, sizeof(wholeScreen))) return false;

  for (int i = 0; i < (int)sizeof(screen); i += 64) {
    Wire.beginTransmission(OLED_ADDRESS);
    Wire.write(0x40);  // "Pixels follow"
    Wire.write(screen + i, 64);
    if (Wire.endTransmission() != 0) return false;
  }
  return true;
}

void setPixel(int x, int y) {
  screen[x + (y / 8) * SCREEN_WIDTH] |= 1 << (y % 8);
}

// Draws text with its top left corner at x, y. Size 1 letters are 5x7 pixels.
void drawText(int x, int y, int size, const char *text) {
  for (; *text; text++, x += 6 * size) {
    int letter = -1;
    if (*text >= '0' && *text <= '9') letter = *text - '0';
    if (*text >= 'A' && *text <= 'Z') letter = *text - 'A' + 10;
    if (letter < 0) continue;  // Leave a space

    // Draw each font dot as a block of size x size pixels
    for (int dotX = 0; dotX < 5 * size; dotX++) {
      for (int dotY = 0; dotY < 7 * size; dotY++) {
        if (FONT[letter][dotX / size] & (1 << (dotY / size))) setPixel(x + dotX, y + dotY);
      }
    }
  }
}

// Normal mode: ON or OFF, as big as fits, in the middle of the screen
void drawLampScreen(bool on) {
  memset(screen, 0, sizeof(screen));
  const char *text = on ? "ON" : "OFF";
  int size = (OLED_HEIGHT == 64) ? 7 : 4;
  int textWidth = (strlen(text) * 6 - 1) * size;
  drawText((SCREEN_WIDTH - textWidth) / 2, (OLED_HEIGHT - 7 * size) / 2, size, text);
}

int graphY(int level) {
  int bottom = OLED_HEIGHT - 1;
  return bottom - constrain(level, 0, GRAPH_MAX) * (bottom - GRAPH_TOP) / GRAPH_MAX;
}

void drawTuningScreen() {
  memset(screen, 0, sizeof(screen));

  // Graph: solid bars are the sound level, the dotted line is the threshold
  int oldest = shownNext;
  int peak = 0;
  for (int x = 0; x < SCREEN_WIDTH; x++) {
    int level = shownLevel[(oldest + x) % SCREEN_WIDTH];
    if (level > peak) peak = level;
    for (int y = graphY(level); y < OLED_HEIGHT; y++) setPixel(x, y);
    if (x % 4 < 2) setPixel(x, graphY(shownThreshold));
  }

  char text[16];
  snprintf(text, sizeof(text), "PEAK  %4d", peak);
  drawText(0, 0, 2, text);
  if (OLED_HEIGHT == 64) {  // The slim screen only has room for one line
    snprintf(text, sizeof(text), "LIMIT %4d", (int)shownThreshold);
    drawText(0, 16, 2, text);
    drawText(0, 32, 2, shownLamp ? "LAMP    ON" : "LAMP   OFF");
  }
}

void displayTask(void *) {
  bool found = false;
  bool drawnLamp = false;
  unsigned long lastDraw = 0;

  while (true) {
    if (!found) {
      found = startScreen();
      if (TUNING_MODE) Serial.println(found ? "OLED found" : "OLED not found, check wiring and OLED_ADDRESS");
      if (!found) vTaskDelay(pdMS_TO_TICKS(1000));  // Pauses only this task, not the mic
      lastDraw = 0;
      continue;
    }

    bool lamp = shownLamp;
    if (TUNING_MODE) {
      drawTuningScreen();
      found = sendScreen();
    } else if (lamp != drawnLamp || lastDraw == 0 || millis() - lastDraw >= 1000) {
      // Redraw when the lamp changes, and once a second in case of a glitch
      drawLampScreen(lamp);
      found = sendScreen();
      drawnLamp = lamp;
      lastDraw = millis();
    }
    vTaskDelay(pdMS_TO_TICKS(50));
  }
}

// ----- Used by ClapSwitch.ino -----

void startDisplay() {
  Wire.begin(OLED_SDA_PIN, OLED_SCL_PIN, 400000);
  xTaskCreatePinnedToCore(displayTask, "display", 4096, NULL, 1, NULL, 0);
}

void showLamp(bool on) {
  shownLamp = on;
}

void showTuning(int level, int threshold) {
  shownLevel[shownNext] = level;
  shownNext = (shownNext + 1) % SCREEN_WIDTH;
  shownThreshold = threshold;
}
