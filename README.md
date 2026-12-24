# Laser Prop with Sound Effects

Science-fiction toy blaster with a laser pointer, LED strip, sounds and an overheat effect.

**Board:** ESP32 Dev Module

## Photos

![Laser Prop with Sound Effects photo](images/photo.png)

## Circuit diagram

![Laser Prop with Sound Effects circuit diagram](images/circuit.png)

## How it works

- Each trigger press fires a burst of three laser flashes with sound.
- One LED turns red per shot. After four shots it overheats, cools down and is ready again.

## Wiring

| Part | Part pin | GPIO |
|---|---|---|
| Trigger button to GND | Signal | 23 |
| Laser module | Signal | 21 |
| Passive buzzer | + | 22 |
| WS2812, 4 LEDs | DIN | 5 |

Also connect power and ground for every part.

## Libraries

Use the esp32 board package by Espressif, version 3.x.

Install these from the Arduino Library Manager:

- Adafruit NeoPixel

## Setup

1. Open [`laser-prop-with-sound-effects.ino`](laser-prop-with-sound-effects.ino) in the Arduino IDE and choose the board.
2. Upload the sketch and open the Serial Monitor to check that it starts.

## Notes

- This is a toy prop. Use a low-power laser and never point it at eyes.
