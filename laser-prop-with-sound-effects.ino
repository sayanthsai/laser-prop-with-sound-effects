// ============================================================
//  LASER BLASTER — ESP32 Sci-Fi Prop
//  ============================================================
//
//  FIRING PATTERN (repeats every 4 trigger presses):
//
//    Press 1  →  3 beams (burst)  → LED 1 RED
//    Press 2  →  3 beams (burst)  → LED 2 RED
//    Press 3  →  3 beams (burst)  → LED 3 RED
//    Press 4  →  3 beams (burst)  → LED 4 RED → OVERHEAT → cooldown → reset
//
//  Hardware:
//    Trigger Button  → GPIO 23  (INPUT_PULLUP, active LOW)
//    Laser Module    → GPIO 21  (OUTPUT, active HIGH)
//    Buzzer          → GPIO 22  (passive buzzer, PWM tone)
//    NeoPixel Strip  → GPIO 5   (4x WS2812 LEDs)
//
//  Board: ESP32 Arduino core
//  Library: Adafruit NeoPixel
// ============================================================

#include <Adafruit_NeoPixel.h>

// ── Pin Definitions ─────────────────────────────────────────

#define PIN_TRIGGER  23
#define PIN_LASER    21
#define PIN_BUZZER   22
#define PIN_NEOPIXEL 5

// ── NeoPixel Config ──────────────────────────────────────────

#define NUM_LEDS     4
Adafruit_NeoPixel strip(NUM_LEDS, PIN_NEOPIXEL, NEO_GRB + NEO_KHZ800);

#define COLOR_GREEN  strip.Color(0, 180, 0)
#define COLOR_RED    strip.Color(200, 0, 0)
#define COLOR_OFF    strip.Color(0, 0, 0)
#define COLOR_ORANGE strip.Color(255, 80, 0)

// ── LEDC Buzzer Channel ──────────────────────────────────────

#define BUZZER_CH  0
#define BUZZER_RES 8

// ── Timing ──────────────────────────────────────────────────

#define BEAM_GAP_MS    300
#define OVERHEAT_FREQ  120
#define OVERHEAT_MS    4000
#define COOLDOWN_MS    3000
#define DEBOUNCE_MS    60

// ── Beams per press ──────────────────────────────────────────

const uint8_t BEAM_PATTERN[] = { 3, 3, 3, 3 };
const uint8_t TOTAL_PRESSES  = sizeof(BEAM_PATTERN);  // = 4

// ── Sound: "Pew" ─────────────────────────────────────────────

struct Note { uint16_t freq; uint16_t dur; };

const Note PEW[] = {
  { 1800, 25 },
  { 1200, 30 },
  {  700, 35 },
};
const uint8_t PEW_LEN = sizeof(PEW) / sizeof(PEW[0]);

// ── Boot jingle ──────────────────────────────────────────────

const Note BOOT[] = {
  {  400, 60  },
  {  600, 60  },
  {  900, 60  },
  { 1300, 80  },
  { 1800, 80  },
  { 2400, 100 },
  { 1800, 50  },
  { 2400, 150 },
};
const uint8_t BOOT_LEN = sizeof(BOOT) / sizeof(BOOT[0]);

// ── Reload jingle ────────────────────────────────────────────

const Note RELOAD[] = {
  {  900, 80  },
  { 1400, 80  },
  { 1900, 120 },
};
const uint8_t RELOAD_LEN = sizeof(RELOAD) / sizeof(RELOAD[0]);

// ── State ────────────────────────────────────────────────────

uint8_t  pressCount   = 0;
bool     weaponLocked = false;

bool     lastBtnState = HIGH;
bool     btnLatch     = false;
uint32_t lastDebounce = 0;


// ============================================================
//  BUZZER HELPERS
// ============================================================

void buzzerTone(uint16_t hz) {
  if (hz == 0) { ledcWrite(PIN_BUZZER, 0); return; }
  ledcWriteTone(PIN_BUZZER, hz);
  ledcWrite(PIN_BUZZER, 128);
}

void buzzerOff() {
  ledcWrite(PIN_BUZZER, 0);
  ledcWriteTone(PIN_BUZZER, 0);
}

void playMelody(const Note* m, uint8_t len) {
  for (uint8_t i = 0; i < len; i++) {
    buzzerTone(m[i].freq);
    delay(m[i].dur);
  }
  buzzerOff();
}


// ============================================================
//  NEOPIXEL HELPERS
// ============================================================

void ledsOff() {
  for (int i = 0; i < NUM_LEDS; i++) strip.setPixelColor(i, COLOR_OFF);
  strip.show();
}

void ledsReady() {
  for (int i = 0; i < NUM_LEDS; i++) strip.setPixelColor(i, COLOR_GREEN);
  strip.show();
}

void ledSpent(uint8_t index) {
  if (index < NUM_LEDS) {
    strip.setPixelColor(index, COLOR_RED);
    strip.show();
  }
}

// LEDs blink orange + buzzer beeps in sync during overheat
void ledOverheatPulse(uint32_t durationMs) {
  uint32_t start = millis();
  bool state = false;
  while (millis() - start < durationMs) {
    for (int i = 0; i < NUM_LEDS; i++)
      strip.setPixelColor(i, state ? COLOR_ORANGE : COLOR_OFF);
    strip.show();

    if (state) {
      buzzerTone(OVERHEAT_FREQ);  // Buzzer ON with LEDs ON
    } else {
      buzzerOff();                // Buzzer OFF with LEDs OFF
    }

    state = !state;
    delay(250);
  }
  buzzerOff();  // Clean stop after loop
}

// Light up LEDs one by one green (boot / reload animation)
void ledsBootSequence() {
  ledsOff();
  for (int i = 0; i < NUM_LEDS; i++) {
    strip.setPixelColor(i, COLOR_GREEN);
    strip.show();
    delay(120);
  }
}


// ============================================================
//  FIRE ONE BEAM  (laser flash + pew sound)
// ============================================================

void fireBeam() {
  digitalWrite(PIN_LASER, HIGH);
  playMelody(PEW, PEW_LEN);
  digitalWrite(PIN_LASER, LOW);
}


// ============================================================
//  FIRE A BURST OF N BEAMS
// ============================================================

void fireBurst(uint8_t beams) {
  for (uint8_t i = 0; i < beams; i++) {
    fireBeam();
    if (i < beams - 1) delay(BEAM_GAP_MS);
  }
}


// ============================================================
//  OVERHEAT SEQUENCE
// ============================================================

void overheatSequence() {
  weaponLocked = true;

  Serial.println();
  Serial.println("  >>> All Bullets Spent — Weapon Overheated!");
  Serial.println("  [!] Cooling down — hold your fire...");

  // Blink orange + buzzer beep in sync for OVERHEAT_MS
  ledOverheatPulse(OVERHEAT_MS);

  // Cooldown: silence + LEDs off
  ledsOff();
  delay(COOLDOWN_MS);

  // Reset state
  pressCount   = 0;
  weaponLocked = false;

  // Reload animation + jingle
  ledsBootSequence();
  playMelody(RELOAD, RELOAD_LEN);

  Serial.println("  [OK] Weapon reloaded — ready to fire!\n");
}


// ============================================================
//  TRIGGER PRESS HANDLER
// ============================================================

void handlePress() {
  pressCount++;

  uint8_t beams = BEAM_PATTERN[pressCount - 1];

  Serial.printf("  Press %d → Firing %d-beam burst | LED %d RED\n",
                pressCount, beams, pressCount);

  fireBurst(beams);

  // Turn this press's LED red after burst completes
  ledSpent(pressCount - 1);

  Serial.printf("  Shot %d Complete\n", pressCount);

  if (pressCount >= TOTAL_PRESSES) {
    Serial.println("  >>> All 4 shots fired!");
    overheatSequence();
  }
}


// ============================================================
//  DEBOUNCE TRIGGER READ
// ============================================================

bool readTrigger() {
  bool state = digitalRead(PIN_TRIGGER);

  if (state != lastBtnState) lastDebounce = millis();
  lastBtnState = state;

  if ((millis() - lastDebounce) >= DEBOUNCE_MS) {
    if (state == LOW && !btnLatch) { btnLatch = true;  return true; }
    if (state == HIGH)               btnLatch = false;
  }
  return false;
}


// ============================================================
//  BOOT SEQUENCE
// ============================================================

void bootSequence() {
  Serial.println();
  Serial.println("==========================================");
  Serial.println("   LASER BLASTER v4.1 — ESP32");
  Serial.println("   4 Shots x 3-Beam Burst each");
  Serial.println("   LEDs: GREEN = loaded | RED = spent");
  Serial.println("   Overheat: ORANGE blink + buzzer sync");
  Serial.println("==========================================");
  Serial.printf( "   Trigger  → GPIO %d\n", PIN_TRIGGER);
  Serial.printf( "   Laser    → GPIO %d\n", PIN_LASER);
  Serial.printf( "   Buzzer   → GPIO %d\n", PIN_BUZZER);
  Serial.printf( "   NeoPixel → GPIO %d  (%d LEDs)\n", PIN_NEOPIXEL, NUM_LEDS);
  Serial.println();
  Serial.println("  Booting...");

  ledsBootSequence();
  digitalWrite(PIN_LASER, HIGH); delay(120); digitalWrite(PIN_LASER, LOW);
  playMelody(BOOT, BOOT_LEN);

  Serial.println("  All systems online.");
  Serial.println("  Pull trigger to fire. (4 shots loaded)\n");
  Serial.println("  Press 1 → 3-beam burst | LED 1 RED");
  Serial.println("  Press 2 → 3-beam burst | LED 2 RED");
  Serial.println("  Press 3 → 3-beam burst | LED 3 RED");
  Serial.println("  Press 4 → 3-beam burst | LED 4 RED → OVERHEAT\n");
}


// ============================================================
//  SETUP
// ============================================================

void setup() {
  Serial.begin(115200);

  pinMode(PIN_TRIGGER, INPUT_PULLUP);
  pinMode(PIN_LASER,   OUTPUT);
  digitalWrite(PIN_LASER, LOW);

  ledcAttach(PIN_BUZZER, 5000, BUZZER_RES);
  ledcWrite(PIN_BUZZER, 0);

  strip.begin();
  strip.setBrightness(80);  // 0–255, adjust for your power supply
  strip.show();

  bootSequence();
}


// ============================================================
//  MAIN LOOP
// ============================================================

void loop() {
  if (weaponLocked) return;

  if (readTrigger()) {
    handlePress();
  }
}

// ============================================================
//  SERIAL MONITOR OUTPUT EXAMPLE:
//
//  Press 1 → Firing 3-beam burst | LED 1 RED
//  Shot 1 Complete
//
//  Press 2 → Firing 3-beam burst | LED 2 RED
//  Shot 2 Complete
//
//  Press 3 → Firing 3-beam burst | LED 3 RED
//  Shot 3 Complete
//
//  Press 4 → Firing 3-beam burst | LED 4 RED
//  Shot 4 Complete
//  >>> All 4 shots fired!
//  [!] Cooling down — hold your fire...
//      [LEDs pulse ORANGE + buzzer beeps in sync for 4s]
//      [LEDs off + silence for 3s cooldown]
//  [OK] Weapon reloaded — ready to fire!
//      [LEDs fill GREEN one by one + reload jingle]
//
//  (cycle repeats)
// ============================================================
