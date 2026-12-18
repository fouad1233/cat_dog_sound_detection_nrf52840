# Dog / Cat Sound Detection on nRF52840

Listens through the onboard microphone of an **Adafruit Feather nRF52840 Sense** and classifies the sound every 500 ms with an [Edge Impulse](https://edgeimpulse.com) model ([Edge Impulse project](https://studio.edgeimpulse.com/studio/1195117)). The onboard NeoPixel shows the result:

| Sound | LED |
|-------|-----|
| Dog   | 🔴 Red |
| Cat   | 🟢 Green |
| Other | 🔵 Blue |

White at boot means starting up; blinking purple means the microphone or memory failed to initialise.

## How it works

The model was trained on **2 s** audio windows at 16 kHz (MFCC features + a small neural network). It runs in Edge Impulse's *continuous* mode, so every prediction still covers the last 2 s, but a new one comes out every 500 ms.

### Sliding 2 s window

The 2 s window is split into `EI_CLASSIFIER_SLICES_PER_MODEL_WINDOW = 4` slices of 500 ms. Each call to `run_classifier_continuous()` gets only the newest slice. The SDK computes MFCCs for that slice, drops the oldest slice's features from its stored 2 s feature matrix, appends the new ones, and runs the network on the whole matrix:

```
call 1: [ s1 ]                 → window not full, no inference
call 2: [ s1 s2 ]              → not full
call 3: [ s1 s2 s3 ]           → not full
call 4: [ s1 s2 s3 s4 ]        → inference on 0–2.0 s
call 5: [ s2 s3 s4 s5 ]        → inference on 0.5–2.5 s
call 6: [ s3 s4 s5 s6 ]        → inference on 1.0–3.0 s
```

Consecutive windows overlap by 1.5 s, so each sound is seen four times as it slides through. Because the SDK keeps features rather than raw audio, the firmware only needs 500 ms of raw audio in RAM.

The value 4 is Edge Impulse's default for Arduino exports (in `model_metadata.h`, not changed here). 2 s ÷ 4 = 500 ms. A `static_assert` in `main.cpp` stops the build if a new export makes the slice anything other than 500 ms.

### Audio buffers

| Buffer | Size | Purpose |
|--------|------|---------|
| `inference.buffers[0]`, `[1]` | 8000 samples (16 KB) each | Double buffer. The PDM interrupt writes one slice while the classifier reads the previous one, so recording never pauses during inference. |
| `pdmBuffer` | 4000 samples (8 KB) | Landing area for `PDM.read()`. PDM chunks don't line up with slice boundaries, so samples are copied from here into the active buffer, which swaps when full. Allocated once instead of on the interrupt stack. |

40 KB in total, of the board's 248 KB RAM.

### Timing

Each slice takes about 185 ms to process on the board (≈171 ms DSP, ≈14 ms inference), well under the 500 ms budget. If inference ever falls behind, the serial output prints `WARN: audio buffer overrun`.

The LED shows the label with the highest score.

## Hardware

- [Adafruit Feather nRF52840 Sense](https://www.adafruit.com/product/4516) (PDM microphone + NeoPixel onboard)
- USB cable (or a LiPo battery; the firmware does not wait for USB serial)

## Build and flash

Requires [PlatformIO](https://platformio.org) (VS Code extension or CLI).

```bash
pio run -t upload
pio device monitor
```

`platformio.ini` pins the port to `/dev/cu.usbmodem*` (macOS) so PlatformIO doesn't pick a Bluetooth serial port. On Linux use `/dev/ttyACM*`, on Windows the board's `COM` port.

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

To change the update rate, override the slice count in `platformio.ini` instead of editing the library (and update the `static_assert` in `main.cpp`):

```ini
build_flags = -DEI_CLASSIFIER_SLICES_PER_MODEL_WINDOW=2   ; 2 s / 2 = 1000 ms updates
```

## Updating the model

The model is trained in the [Edge Impulse project](https://studio.edgeimpulse.com/studio/1195117) (project ID 1195117). Export a new **Arduino library** from its Deployment page and replace `lib/dog_cat_detection_inferencing/` with it. If the library name changes, update the `#include` in `src/main.cpp`. The labels must stay `dog`, `cat` and `other`, or the LED mapping in `show_label()` needs updating.
