# Dog / Cat Sound Detection on nRF52840

Listens through the onboard microphone of an **Adafruit Feather nRF52840 Sense** and classifies the sound every 500 ms with an [Edge Impulse](https://edgeimpulse.com) model. The onboard NeoPixel shows the result:

| Sound | LED |
|-------|-----|
| Dog   | 🔴 Red |
| Cat   | 🟢 Green |
| Other | 🔵 Blue |

White at boot means starting up; blinking purple means the microphone or memory failed to initialise.

## How it works

- The model takes a 2 s audio window at 16 kHz (MFCC features + a small neural network).
- It runs in Edge Impulse's *continuous* mode: the window is split into four 500 ms slices, so a new prediction comes out every 500 ms while audio keeps recording in a double buffer.
- Each slice takes about 185 ms to process on the board (≈171 ms DSP, ≈14 ms inference), so the processing keeps up with real time.
- The LED shows the label with the highest score.

## Hardware

- [Adafruit Feather nRF52840 Sense](https://www.adafruit.com/product/4516) (PDM microphone + NeoPixel onboard)
- USB cable (or a LiPo battery; the firmware does not wait for USB serial)

## Build and flash

Requires [PlatformIO](https://platformio.org) (VS Code extension or CLI).

```bash
pio run -t upload
pio device monitor
```

The serial monitor (115200 baud) prints the scores for each prediction:

```
cat=0.00 dog=0.99 other=0.01 -> dog  (dsp 171 ms, nn 14 ms)
```

## Project layout

```
platformio.ini                       board, framework, NeoPixel dependency
src/main.cpp                         audio capture, inference loop, LED
lib/dog_cat_detection_inferencing/   Edge Impulse Arduino library export (unmodified)
```

`src/main.cpp` is adapted from the Edge Impulse `nano_ble33_sense_microphone_continuous` example.

## Tuning

In `src/main.cpp`:

- `LED_BRIGHTNESS`: LED brightness (0–255).
- `MIC_GAIN` (default 70, max 127): microphone gain. Lower it if loud rooms get misclassified, raise it if quiet sounds are missed.

## Updating the model

Export a new **Arduino library** from Edge Impulse and replace `lib/dog_cat_detection_inferencing/` with it. If the library name changes, update the `#include` in `src/main.cpp`. The labels must stay `dog`, `cat` and `other`, or the LED mapping in `show_label()` needs updating.
