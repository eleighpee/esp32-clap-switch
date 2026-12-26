/*
  ClapSwitch - double-clap light switch
  Board: original ESP32 DevKit (WROOM)   Mic: MAX9814   Output: relay module

  Clap twice  -> lamp toggles
  Clap once   -> nothing (the blue LED blinks to show it heard you)
  Clap 3+     -> ignored
  Push button -> lamp toggles

  DANGER: the relay switches 220V mains. Read the checklist in README.md first.
*/

#include "driver/gpio.h"  // Part of the ESP32 core. Used once, for a flicker-free start.

// ===================== SETTINGS =====================

// --- Modes ---
const bool TUNING_MODE       = false;  // true = show levels on the OLED and Serial Plotter, relay stays off
const bool RELAY_ACTIVE_HIGH = false;  // false = relay module that turns on with a LOW signal

// --- Pins ---
const int MIC_PIN      = 34;  // MAX9814 OUT
const int RELAY_PIN    = 26;  // Relay IN
const int LED_PIN      = 2;   // Onboard status LED
const int BUTTON_PIN   = 33;  // Push button between this pin and GND
const int OLED_SDA_PIN = 21;
const int OLED_SCL_PIN = 22;

// --- OLED screen ---
const int OLED_ADDRESS = 0x3C;  // A few screens use 0x3D
const int OLED_HEIGHT  = 64;    // 64 for the common 0.96" screen, 32 for the slim 0.91" one

// --- Loudness (peak-to-peak ADC counts, 0 to 4095) ---
const int   MIN_JUMP         = 1000;  // Clap must be at least this far above the background
const float BACKGROUND_RATIO = 2.5;   // ...and at least this many times the background
const float BACKGROUND_SPEED = 0.02;  // How fast the background adapts (0.02 = about half a second)

// --- Shape of one clap ---
const unsigned long WINDOW_MS     = 10;   // Length of each loudness measurement
const unsigned long CLAP_RISE_MS  = 40;   // Must reach its loudest point within this time
const unsigned long CLAP_FADE_MS  = 120;  // Must have died away within this time
const float         FADE_FRACTION = 0.4;  // "Died away" = below this fraction of its peak

// --- Clap pattern (all measured from the start of each clap) ---
const unsigned long ECHO_IGNORE_MS     = 150;  // Ignore sounds this soon after a clap
const unsigned long SECOND_CLAP_MAX_MS = 600;  // Second clap must start within this time
const unsigned long THIRD_CLAP_WAIT_MS = 650;  // Wait this long for a third clap before switching.
                                               // Lower = lamp reacts sooner, but a steady music
                                               // beat is more likely to switch it.
// --- Other timings ---
const unsigned long RELAY_IGNORE_MS   = 500;   // Ignore the mic after the relay clicks
const unsigned long STARTUP_IGNORE_MS = 1500;  // Let the mic settle after power-up
const unsigned long LED_BLINK_MS      = 80;    // Length of the first-clap blink
const unsigned long PLOT_EVERY_MS     = 50;    // How often TUNING_MODE updates the screen and plotter
const unsigned long DEBOUNCE_MS       = 30;    // Button must be steady this long to count

#include "Display.h"  // Second tab. Must come after the settings above.

// ===================== VARIABLES =====================

// What the mic is hearing right now
enum SoundState {
  QUIET,       // Waiting for a loud sound
  CHECKING,    // Heard a jump, checking whether it dies away like a clap
  WAIT_QUIET   // Waiting for the sound to finish before listening again
};
SoundState soundState = WAIT_QUIET;
unsigned long soundStart = 0;      // When the current sound started
unsigned long soundPeakTime = 0;   // When it was loudest
int soundPeak = 0;                 // How loud it got

// Loudness measurement
unsigned long windowStart = 0;
int windowMin = 4095;
int windowMax = 0;
float background = 0;

// Clap counting: 0 = none, 1 = first, 2 = second, 3 = too many
int clapCount = 0;
unsigned long lastClapTime = 0;

// Ignoring the mic after power-up or a relay click
unsigned long ignoreStart = 0;
unsigned long ignoreLength = 0;

// Outputs
bool lampOn = false;
bool ledOn = false;
unsigned long ledStart = 0;

// Push button (reads LOW while pressed)
int buttonState = HIGH;        // Last steady state
int buttonLastReading = HIGH;
unsigned long buttonChangeTime = 0;

// ===================== SETUP AND LOOP =====================

void setup() {
  startRelayOff();  // Always first, so the relay never flickers

  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);

  pinMode(BUTTON_PIN, INPUT_PULLUP);
  buttonState = LOW;  // So a button held during power-up must be released first

  if (TUNING_MODE) Serial.begin(115200);
  startDisplay();

  windowStart = millis();
  ignoreMic(STARTUP_IGNORE_MS);
}

void loop() {
  unsigned long now = millis();
  updateLed(now);
  checkButton(now);

  // Take as many mic readings as we can, remembering the lowest and highest
  int reading = analogRead(MIC_PIN);
  if (reading < windowMin) windowMin = reading;
  if (reading > windowMax) windowMax = reading;

  // Every 10ms, work out how loud it was and start a new window
  if (now - windowStart >= WINDOW_MS) {
    int level = windowMax - windowMin;  // Peak-to-peak
    processLevel(level, windowStart, now);
    windowStart = now;
    windowMin = 4095;
    windowMax = 0;
  }
}

// ===================== CLAP DETECTION =====================

// Runs once per window
void processLevel(int level, unsigned long levelStart, unsigned long now) {
  // The threshold rises when the room gets noisier
  float threshold = max(background + MIN_JUMP, background * BACKGROUND_RATIO);

  if (TUNING_MODE) plotLevels(level, threshold, now);

  // Learn the background, but not from the first moments of a loud sound
  bool loudSoundJustStarted = (soundState != QUIET) && (now - soundStart < ECHO_IGNORE_MS);
  if (!loudSoundJustStarted) {
    background += (level - background) * BACKGROUND_SPEED;
  }

  if (now - ignoreStart < ignoreLength) return;  // Not listening for claps yet

  checkForClap(level, threshold, levelStart, now);
  checkPattern(now);
}

// Decides whether a loud sound has the shape of a clap
void checkForClap(int level, float threshold, unsigned long levelStart, unsigned long now) {
  switch (soundState) {

    case QUIET:
      if (level > threshold) {
        soundStart = levelStart;
        soundPeakTime = levelStart;
        soundPeak = level;
        soundState = CHECKING;
      }
      break;

    case CHECKING:
      if (level > soundPeak) {
        soundPeak = level;
        soundPeakTime = levelStart;
      }
      if (level < soundPeak * FADE_FRACTION) {
        // It died away quickly. If it also rose quickly, it is a clap.
        if (soundPeakTime - soundStart <= CLAP_RISE_MS) {
          clapHeard(soundStart);
        } else {
          notAClap(now);
        }
        soundState = WAIT_QUIET;
      } else if (now - soundStart > CLAP_FADE_MS) {
        // Still loud, so it is talking, music or noise.
        notAClap(now);
        soundState = WAIT_QUIET;
      }
      break;

    case WAIT_QUIET:
      // Echoes land here, so they are never counted
      if (level < threshold && now - soundStart >= ECHO_IGNORE_MS) {
        soundState = QUIET;
      }
      break;
  }
}

// Counts claps. clapTime is when the clap started.
void clapHeard(unsigned long clapTime) {
  if (clapCount == 1 && clapTime - lastClapTime > SECOND_CLAP_MAX_MS) {
    clapCount = 0;  // Too late to be a second clap, so treat it as a new first clap
  }

  if (clapCount < 3) clapCount++;
  lastClapTime = clapTime;

  if (clapCount == 1) blinkLed();
}

// A loud sound that isn't a clap cancels the pattern
void notAClap(unsigned long now) {
  if (clapCount == 3) {
    lastClapTime = now;  // Still noisy after too many claps, so keep ignoring
  } else {
    clapCount = 0;
  }
}

// Acts once enough time has passed to be sure of the pattern
void checkPattern(unsigned long now) {
  if (soundState == CHECKING) return;  // A sound is still being checked

  unsigned long sinceLastClap = now - lastClapTime;

  if (clapCount == 1 && sinceLastClap > SECOND_CLAP_MAX_MS + CLAP_FADE_MS) {
    clapCount = 0;  // Single clap: forget it
  } else if (clapCount == 2 && sinceLastClap > THIRD_CLAP_WAIT_MS) {
    clapCount = 0;  // Exactly two claps: switch the lamp
    toggleLamp();
  } else if (clapCount == 3 && sinceLastClap > THIRD_CLAP_WAIT_MS) {
    clapCount = 0;  // Three or more claps, now finished: ignore them all
  }
}

void ignoreMic(unsigned long howLong) {
  ignoreStart = millis();
  ignoreLength = howLong;
  soundState = WAIT_QUIET;
  clapCount = 0;
}

// ===================== RELAY =====================

void startRelayOff() {
  // Choose the "off" level BEFORE making the pin an output. digitalWrite() can't do
  // this on newer ESP32 cores because it ignores pins that aren't outputs yet.
  gpio_set_level((gpio_num_t)RELAY_PIN, RELAY_ACTIVE_HIGH ? LOW : HIGH);
  pinMode(RELAY_PIN, OUTPUT);
  setLamp(false);
}

void setLamp(bool on) {
  lampOn = on;
  showLamp(on);
  bool relayOn = on && !TUNING_MODE;  // Never switch the relay on while tuning
  digitalWrite(RELAY_PIN, relayOn == RELAY_ACTIVE_HIGH ? HIGH : LOW);
}

void toggleLamp() {
  setLamp(!lampOn);
  ignoreMic(RELAY_IGNORE_MS);  // So the relay click can't count as a clap
}

// ===================== PUSH BUTTON =====================

void checkButton(unsigned long now) {
  int reading = digitalRead(BUTTON_PIN);

  if (reading != buttonLastReading) {  // Changed or bouncing, so restart the timer
    buttonLastReading = reading;
    buttonChangeTime = now;
  }

  if (reading != buttonState && now - buttonChangeTime >= DEBOUNCE_MS) {
    buttonState = reading;
    if (buttonState == LOW) toggleLamp();  // Act on the press, not the release
  }
}

// ===================== STATUS LED =====================

void blinkLed() {
  digitalWrite(LED_PIN, HIGH);
  ledOn = true;
  ledStart = millis();
}

void updateLed(unsigned long now) {
  if (ledOn && now - ledStart >= LED_BLINK_MS) {
    digitalWrite(LED_PIN, LOW);
    ledOn = false;
  }
}

// ===================== TUNING =====================

// Shows the loudest level since the last update, so short claps still show up
void plotLevels(int level, float threshold, unsigned long now) {
  static unsigned long lastPlot = 0;
  static int loudest = 0;

  if (level > loudest) loudest = level;
  if (now - lastPlot < PLOT_EVERY_MS) return;

  Serial.printf("Level:%d,Background:%d,Threshold:%d\n", loudest, (int)background, (int)threshold);
  showTuning(loudest, threshold);
  lastPlot = now;
  loudest = 0;
}
