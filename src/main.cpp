/**
 * @file main.cpp
 * @brief Dog / cat sound detection on Adafruit Feather nRF52840 Sense
 *
 * NeoPixel: red = dog, green = cat, blue = other. Updates every 500 ms.
 * Based on Edge Impulse's nano_ble33_sense_microphone_continuous example.
 */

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

// ============================================================================
// Settings
// ============================================================================

#define LED_BRIGHTNESS  40  // 0-255
#define MIC_GAIN        70  // from the smart shower project; PDM default is 20, max 127

// ============================================================================
// Globals
// ============================================================================

/** Double buffer: PDM fills one while the classifier reads the other */
typedef struct {
  int16_t *buffers[2];
  volatile uint8_t buf_select;
  volatile uint32_t buf_count;
  volatile bool buf_ready;
} inference_t;

static inference_t inference;
static int16_t *pdmBuffer;
static Adafruit_NeoPixel pixel(1, PIN_NEOPIXEL, NEO_GRB + NEO_KHZ800);

// ============================================================================
// Function prototypes
// ============================================================================

static void pdm_data_ready_inference_callback(void);
static bool microphone_inference_start(void);
static void microphone_inference_record(void);
static int microphone_audio_signal_get_data(size_t offset, size_t length, float *out_ptr);
static size_t get_top_label(const ei_impulse_result_t *result);
static void show_label(const char *label);
static void print_result(const ei_impulse_result_t *result, const char *label);
static void set_color(uint8_t r, uint8_t g, uint8_t b);
static void halt(const char *msg);

// ============================================================================
// Arduino setup / loop
// ============================================================================

void setup() {
  Serial.begin(115200);
  for (uint32_t t = millis(); !Serial && millis() - t < 2000;) delay(10);  // don't block without USB

  pixel.begin();
  set_color(LED_BRIGHTNESS, LED_BRIGHTNESS, LED_BRIGHTNESS);  // white = starting

  run_classifier_init();

  if (!microphone_inference_start()) halt("ERR: failed to start microphone");

  Serial.println("Listening: red=dog green=cat blue=other");
}

void loop() {
  microphone_inference_record();

  signal_t signal;
  signal.total_length = EI_CLASSIFIER_SLICE_SIZE;
  signal.get_data = &microphone_audio_signal_get_data;

  ei_impulse_result_t result = {0};
  EI_IMPULSE_ERROR err = run_classifier_continuous(&signal, &result, false);
  if (err != EI_IMPULSE_OK) {
    Serial.print("ERR: classifier failed ");
    Serial.println(err);
    return;
  }

  const char *label = result.classification[get_top_label(&result)].label;
  show_label(label);
  print_result(&result, label);
}

// ============================================================================
// Microphone
// ============================================================================

/**
 * @brief PDM data callback (ISR context)
 *        Fills the active buffer; swaps buffers when a 500 ms slice is full
 */
static void pdm_data_ready_inference_callback(void) {
  int bytesRead = PDM.read((char *)pdmBuffer, PDM.available());

  for (int i = 0; i < bytesRead / 2; i++) {
    inference.buffers[inference.buf_select][inference.buf_count++] = pdmBuffer[i];
    if (inference.buf_count >= EI_CLASSIFIER_SLICE_SIZE) {
      inference.buf_select ^= 1;
      inference.buf_count = 0;
      inference.buf_ready = true;
    }
  }
}

/**
 * @brief Allocate buffers and start PDM at the model's sample rate
 */
static bool microphone_inference_start(void) {
  inference.buffers[0] = (int16_t *)malloc(EI_CLASSIFIER_SLICE_SIZE * sizeof(int16_t));
  inference.buffers[1] = (int16_t *)malloc(EI_CLASSIFIER_SLICE_SIZE * sizeof(int16_t));
  pdmBuffer = (int16_t *)malloc(EI_CLASSIFIER_SLICE_SIZE / 2 * sizeof(int16_t));
  if (!inference.buffers[0] || !inference.buffers[1] || !pdmBuffer) return false;

  inference.buf_select = 0;
  inference.buf_count = 0;
  inference.buf_ready = false;

  PDM.onReceive(&pdm_data_ready_inference_callback);
  PDM.setBufferSize(EI_CLASSIFIER_SLICE_SIZE / 2 * sizeof(int16_t));

  // One channel (mono), 16 kHz
  if (!PDM.begin(1, EI_CLASSIFIER_FREQUENCY)) return false;

  PDM.setGain(MIC_GAIN);
  return true;
}

/**
 * @brief Block until the next 500 ms slice is ready
 */
static void microphone_inference_record(void) {
  if (inference.buf_ready) Serial.println("WARN: audio buffer overrun (inference slower than 500 ms)");
  while (!inference.buf_ready) delay(1);
  inference.buf_ready = false;
}

/**
 * @brief Give the classifier the slice that just finished recording
 */
static int microphone_audio_signal_get_data(size_t offset, size_t length, float *out_ptr) {
  numpy::int16_to_float(&inference.buffers[inference.buf_select ^ 1][offset], out_ptr, length);
  return 0;
}

// ============================================================================
// Results / LED
// ============================================================================

/**
 * @brief Index of the label with the highest score
 */
static size_t get_top_label(const ei_impulse_result_t *result) {
  size_t best = 0;
  for (size_t i = 1; i < EI_CLASSIFIER_LABEL_COUNT; i++) {
    if (result->classification[i].value > result->classification[best].value) best = i;
  }
  return best;
}

/**
 * @brief Red = dog, green = cat, blue = anything else
 */
static void show_label(const char *label) {
  if (strcmp(label, "dog") == 0)      set_color(LED_BRIGHTNESS, 0, 0);
  else if (strcmp(label, "cat") == 0) set_color(0, LED_BRIGHTNESS, 0);
  else                                set_color(0, 0, LED_BRIGHTNESS);
}

/**
 * @brief e.g. "cat=0.00 dog=0.99 other=0.01 -> dog  (dsp 171 ms, nn 14 ms)"
 */
static void print_result(const ei_impulse_result_t *result, const char *label) {
  for (size_t i = 0; i < EI_CLASSIFIER_LABEL_COUNT; i++) {
    Serial.print(result->classification[i].label);
    Serial.print('=');
    Serial.print(result->classification[i].value, 2);
    Serial.print(' ');
  }
  Serial.print("-> ");
  Serial.print(label);
  Serial.print("  (dsp ");
  Serial.print(result->timing.dsp);
  Serial.print(" ms, nn ");
  Serial.print(result->timing.classification);
  Serial.println(" ms)");
}

static void set_color(uint8_t r, uint8_t g, uint8_t b) {
  pixel.setPixelColor(0, pixel.Color(r, g, b));
  pixel.show();
}

/**
 * @brief Stop here forever, blinking purple
 */
static void halt(const char *msg) {
  while (true) {
    Serial.println(msg);
    set_color(LED_BRIGHTNESS, 0, LED_BRIGHTNESS);
    delay(250);
    set_color(0, 0, 0);
    delay(250);
  }
}
