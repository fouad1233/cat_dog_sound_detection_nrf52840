// Dog / cat / other sound detection on Adafruit Feather nRF52840 Sense.
// NeoPixel: red = dog, green = cat, blue = other. Updates every 500 ms.
// Based on Edge Impulse's nano_ble33_sense_microphone_continuous example.

#include <Arduino.h>
#include <PDM.h>
#include <Adafruit_NeoPixel.h>
#include <dog_cat_detection_inferencing.h>

#if EI_CLASSIFIER_SENSOR != EI_CLASSIFIER_SENSOR_MICROPHONE
#error "Invalid model for current sensor."
#endif

// The model sees a 2 s window, split into 4 slices of 500 ms each,
// so run_classifier_continuous gives a fresh result every 500 ms.
static_assert(EI_CLASSIFIER_SLICE_SIZE == EI_CLASSIFIER_FREQUENCY / 2, "slice is not 500 ms");

static Adafruit_NeoPixel pixel(1, PIN_NEOPIXEL, NEO_GRB + NEO_KHZ800);
static const uint8_t BRIGHTNESS = 40;  // ponytail: 0-255, raise if too dim

// Double buffer: PDM fills one while the classifier reads the other.
static int16_t *buffers[2];
static int16_t *pdmBuffer;
static volatile uint8_t bufSelect = 0;
static volatile uint32_t bufCount = 0;
static volatile bool bufReady = false;

static void onPdmData() {
    int bytesRead = PDM.read((char *)pdmBuffer, PDM.available());
    for (int i = 0; i < bytesRead / 2; i++) {
        buffers[bufSelect][bufCount++] = pdmBuffer[i];
        if (bufCount >= EI_CLASSIFIER_SLICE_SIZE) {
            bufSelect ^= 1;
            bufCount = 0;
            bufReady = true;
        }
    }
}

static int getAudio(size_t offset, size_t length, float *out) {
    numpy::int16_to_float(&buffers[bufSelect ^ 1][offset], out, length);
    return 0;
}

static void setColor(uint8_t r, uint8_t g, uint8_t b) {
    pixel.setPixelColor(0, pixel.Color(r, g, b));
    pixel.show();
}

static void halt(const char *msg) {
    while (true) {
        Serial.println(msg);
        setColor(BRIGHTNESS, 0, BRIGHTNESS);  // purple blink = error
        delay(250);
        setColor(0, 0, 0);
        delay(250);
    }
}

void setup() {
    Serial.begin(115200);
    for (uint32_t t = millis(); !Serial && millis() - t < 2000;) delay(10);  // don't block without USB

    pixel.begin();
    pixel.setBrightness(255);
    setColor(BRIGHTNESS, BRIGHTNESS, BRIGHTNESS);  // white = starting

    buffers[0] = (int16_t *)malloc(EI_CLASSIFIER_SLICE_SIZE * sizeof(int16_t));
    buffers[1] = (int16_t *)malloc(EI_CLASSIFIER_SLICE_SIZE * sizeof(int16_t));
    pdmBuffer = (int16_t *)malloc(EI_CLASSIFIER_SLICE_SIZE / 2 * sizeof(int16_t));
    if (!buffers[0] || !buffers[1] || !pdmBuffer) halt("ERR: out of memory for audio buffers");

    run_classifier_init();

    PDM.onReceive(onPdmData);
    PDM.setBufferSize(EI_CLASSIFIER_SLICE_SIZE / 2 * sizeof(int16_t));
    if (!PDM.begin(1, EI_CLASSIFIER_FREQUENCY)) halt("ERR: failed to start PDM microphone");
    PDM.setGain(127);  // ponytail: calibration knob, lower if "other" gets misread in loud rooms

    Serial.println("Listening: red=dog green=cat blue=other");
}

void loop() {
    if (bufReady) Serial.println("WARN: audio buffer overrun (inference slower than 500 ms)");
    while (!bufReady) delay(1);
    bufReady = false;

    signal_t signal;
    signal.total_length = EI_CLASSIFIER_SLICE_SIZE;
    signal.get_data = &getAudio;
    ei_impulse_result_t result = {0};
    EI_IMPULSE_ERROR err = run_classifier_continuous(&signal, &result, false);
    if (err != EI_IMPULSE_OK) {
        Serial.print("ERR: classifier failed ");
        Serial.println(err);
        return;
    }

    size_t best = 0;
    for (size_t i = 1; i < EI_CLASSIFIER_LABEL_COUNT; i++)
        if (result.classification[i].value > result.classification[best].value) best = i;

    const char *label = result.classification[best].label;
    if (strcmp(label, "dog") == 0)      setColor(BRIGHTNESS, 0, 0);
    else if (strcmp(label, "cat") == 0) setColor(0, BRIGHTNESS, 0);
    else                                setColor(0, 0, BRIGHTNESS);

    for (size_t i = 0; i < EI_CLASSIFIER_LABEL_COUNT; i++) {
        Serial.print(result.classification[i].label);
        Serial.print('=');
        Serial.print(result.classification[i].value, 2);
        Serial.print(' ');
    }
    Serial.print("-> ");
    Serial.print(label);
    Serial.print("  (dsp ");
    Serial.print(result.timing.dsp);
    Serial.print(" ms, nn ");
    Serial.print(result.timing.classification);
    Serial.println(" ms)");
}
