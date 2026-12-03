#include <Arduino.h>
#include <EEPROM.h>
#include <ESP8266WiFi.h>
#include <ESP8266HTTPClient.h>
#include <WiFiClientSecure.h>
#include <Wire.h>
#include <HX711.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "user_config.h"

// ESP-12E / NodeMCU wiring. D-labels are shown in the comments where common.
static const uint8_t HX_DOUT_PIN = 4;        // GPIO4, often D2
static const uint8_t HX_SCK_PIN = 5;         // GPIO5, often D1
static const uint8_t OLED_SDA_PIN = 12;      // GPIO12, often D6
static const uint8_t OLED_SCL_PIN = 13;      // GPIO13, often D7
static const uint8_t IR_PIN = 14;            // GPIO14, often D5
static const uint8_t REFILL_BUTTON_PIN = 16; // GPIO16, often D0
static const uint8_t EMPTY_LED_PIN = 15;     // GPIO15, often D8

static const uint8_t OLED_ADDRESS = 0x3C;
static const uint8_t IR_ACTIVE_LEVEL = HIGH; // Change to HIGH for an active-high sensor.
static const bool IR_ENABLED = true;

static const float EMPTY_ON_G = 10.0f;
static const float EMPTY_OFF_G = 15.0f;    // Hysteresis prevents LED flicker.
static const float MIN_ATE_G = 5.0f;       // Minimum net food decrease for an ATE event.
static const float WEIGHT_ACTIVITY_G = 5.0f; // Meaningful decrease that restarts the 30 s timer.
static const float MIN_REFILL_RISE_G = 10.0f;
static const float REFILL_STABLE_RANGE_G = 3.0f;
static const uint32_t WEIGHT_PERIOD_MS = 300;
static const uint32_t DISPLAY_PERIOD_MS = 700;
static const uint32_t EATING_STABLE_MS = 30000;
static const uint32_t REFILL_CANDIDATE_WINDOW_MS = 300000; // Confirm refill within 5 min.
static const uint32_t WIFI_RETRY_MS = 10000;
static const uint32_t UPLOAD_RETRY_MS = 5000;
static const uint8_t EEPROM_QUEUE_SIZE = 16;

static const uint32_t EEPROM_MAGIC = 0x50465432; // "PFT2"
static const size_t EEPROM_BYTES = 1024;

struct PendingEvent {
  int32_t duration_s;
  float ate_g;
  int8_t code;
  char key[36];
};

struct PersistentState {
  uint32_t magic;
  float calibration_factor;
  int32_t tare_offset;
  uint32_t event_sequence;
  uint8_t queue_head;
  uint8_t queue_count;
  PendingEvent queue[EEPROM_QUEUE_SIZE];
  uint32_t checksum;
};

HX711 scale;
Adafruit_SSD1306 display(128, 64, &Wire, -1);
PersistentState saved;

bool hxReady = false;
bool calibrated = false;
bool oledReady = false;
bool weightInitialized = false;
bool emptyState = true;
bool lastPirPresent = false;
bool presenceCandidateActive = false;
bool feedingActive = false;
bool refillCandidateActive = false;
bool refillPending = false;

float currentWeightG = 0.0f;
float presenceStartWeightG = 0.0f;
float feedingStartWeightG = 0.0f;
float lastActivityWeightG = 0.0f;
float refillBaselineWeightG = 0.0f;

uint32_t presenceStartMs = 0;
uint32_t feedingStartMs = 0;
uint32_t lastWeightChangeMs = 0;
uint32_t refillCandidateSinceMs = 0;
uint32_t lastWeightMs = 0;
uint32_t lastDisplayMs = 0;
uint32_t nextWifiAttemptMs = 0;
uint32_t lastUploadAttemptMs = 0;
uint32_t lastButtonDebounceMs = 0;

// GPIO16's internal pull-down holds the unpressed button LOW.
int lastButtonRaw = LOW;
int stableButtonState = LOW;

char lastMessage[32] = "Ready";
char serialLine[48];
uint8_t serialLength = 0;

uint32_t stateChecksum(const PersistentState &state) {
  const uint8_t *bytes = reinterpret_cast<const uint8_t *>(&state);
  uint32_t hash = 2166136261UL;
  for (size_t i = 0; i < offsetof(PersistentState, checksum); ++i) {
    hash ^= bytes[i];
    hash *= 16777619UL;
  }
  return hash;
}

bool saveState() {
  saved.magic = EEPROM_MAGIC;
  saved.checksum = stateChecksum(saved);
  EEPROM.put(0, saved);
  return EEPROM.commit();
}

void loadState() {
  EEPROM.begin(EEPROM_BYTES);
  EEPROM.get(0, saved);
  bool valid = saved.magic == EEPROM_MAGIC &&
               saved.queue_head < EEPROM_QUEUE_SIZE &&
               saved.queue_count <= EEPROM_QUEUE_SIZE &&
               saved.checksum == stateChecksum(saved);

  if (!valid) {
    memset(&saved, 0, sizeof(saved));
    saved.magic = EEPROM_MAGIC;
    saved.calibration_factor = 0.0f;
    saved.tare_offset = 0;
    saveState();
  }

  calibrated = isfinite(saved.calibration_factor) &&
               fabsf(saved.calibration_factor) > 0.000001f;
}

void setMessage(const char *message) {
  snprintf(lastMessage, sizeof(lastMessage), "%s", message);
}

void drawOled() {
  if (!oledReady) return;

  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.println("SMART PET FEEDER");
  display.drawLine(0, 11, 127, 11, SSD1306_WHITE);

  display.setCursor(0, 16);
  if (!calibrated) {
    display.println("CALIBRATION NEEDED");
    display.println("Serial: tare, then cal");
  } else {
    display.print("Food: ");
    display.print(currentWeightG, 1);
    display.println(" g");

    if (emptyState) {
      display.setTextSize(2);
      display.setCursor(0, 34);
      display.println("NO FOOD");
      display.setTextSize(1);
    } else if (feedingActive) {
      display.println("Eating detected");
      display.print("Eating: ");
      display.print((millis() - feedingStartMs) / 1000);
      display.println(" sec");
    } else if (refillCandidateActive) {
      display.println("Refill detected");
      display.println("Press refill button");
    } else {
      display.print("Last: ");
      display.println(lastMessage);
    }
  }

  display.setCursor(0, 56);
  display.print(WiFi.status() == WL_CONNECTED ? "WiFi OK" : "WiFi offline");
  display.print("  Queue:");
  display.print(saved.queue_count);
  display.display();
}

void updateEmptyIndicator() {
  if (!calibrated || !weightInitialized) return;

  if (emptyState) {
    if (currentWeightG >= EMPTY_OFF_G) emptyState = false;
  } else {
    if (currentWeightG <= EMPTY_ON_G) emptyState = true;
  }
  digitalWrite(EMPTY_LED_PIN, emptyState ? HIGH : LOW);
}

void updateWeight() {
  if (!calibrated || !scale.is_ready()) return;

  float reading = scale.get_units(2);
  if (!isfinite(reading)) return;
  if (reading < 0.0f) reading = 0.0f;

  if (!weightInitialized) {
    currentWeightG = reading;
    weightInitialized = true;
  } else {
    currentWeightG = 0.70f * currentWeightG + 0.30f * reading;
  }

  updateEmptyIndicator();
}

bool enqueueEvent(int32_t durationS, float amountG, int8_t code) {
  if (saved.queue_count >= EEPROM_QUEUE_SIZE) {
    setMessage("Upload queue full");
    return false;
  }

  uint8_t index = (saved.queue_head + saved.queue_count) % EEPROM_QUEUE_SIZE;
  PendingEvent &event = saved.queue[index];
  memset(&event, 0, sizeof(event));
  event.duration_s = durationS;
  event.ate_g = amountG;
  event.code = code;

  ++saved.event_sequence;
  snprintf(event.key, sizeof(event.key), "%06lX-%08lX-%08lX",
           (unsigned long)ESP.getChipId(),
           (unsigned long)saved.event_sequence,
           (unsigned long)micros());

  ++saved.queue_count;
  saveState();
  return true;
}

void removeQueueHead() {
  if (saved.queue_count == 0) return;
  memset(&saved.queue[saved.queue_head], 0, sizeof(PendingEvent));
  saved.queue_head = (saved.queue_head + 1) % EEPROM_QUEUE_SIZE;
  --saved.queue_count;
  saveState();
}

bool readStableWeight(float &weightG) {
  if (!calibrated) return false;

  const uint8_t sampleCount = 6;
  float minimum = 1000000.0f;
  float maximum = -1000000.0f;
  float sum = 0.0f;

  for (uint8_t i = 0; i < sampleCount; ++i) {
    if (!scale.wait_ready_timeout(1500)) return false;
    float value = scale.get_units(2);
    if (!isfinite(value)) return false;
    sum += value;
    if (value < minimum) minimum = value;
    if (value > maximum) maximum = value;
  }

  if ((maximum - minimum) > REFILL_STABLE_RANGE_G) return false;
  weightG = sum / sampleCount;
  if (weightG < 0.0f) weightG = 0.0f;
  return true;
}

void handleRefill(uint32_t now) {
  if (!calibrated) {
    setMessage("Calibrate first");
    return;
  }
  if (feedingActive) {
    setMessage("Finish eating first");
    return;
  }
  if (!refillCandidateActive ||
      (now - refillCandidateSinceMs) >= REFILL_CANDIDATE_WINDOW_MS) {
    refillCandidateActive = false;
    setMessage("Need PIR and weight rise");
    return;
  }

  refillPending = true;
  setMessage("Measuring refill");
  drawOled();

  float stableWeight = 0.0f;
  if (!readStableWeight(stableWeight)) {
    refillPending = false;
    setMessage("Scale not stable");
    return;
  }

  // A PIR visit and a weight rise arm the refill; the button confirms it.
  if (stableWeight < refillBaselineWeightG + MIN_REFILL_RISE_G) {
    refillCandidateActive = false;
    presenceCandidateActive = IR_ENABLED && lastPirPresent;
    presenceStartWeightG = stableWeight;
    presenceStartMs = millis();
    setMessage("Refill rise not found");
  } else if (enqueueEvent(-1, stableWeight, -1)) {
    currentWeightG = stableWeight;
    weightInitialized = true;
    updateEmptyIndicator();
    refillCandidateActive = false;
    presenceCandidateActive = IR_ENABLED && lastPirPresent;
    presenceStartWeightG = stableWeight;
    presenceStartMs = millis();
    setMessage("REFILL recorded");
  }
  refillPending = false;
  drawOled();
}

void handleRefillButton(uint32_t now) {
  int raw = digitalRead(REFILL_BUTTON_PIN);
  if (raw != lastButtonRaw) {
    lastButtonRaw = raw;
    lastButtonDebounceMs = now;
  }

  if ((now - lastButtonDebounceMs) > 40 && raw != stableButtonState) {
    stableButtonState = raw;
    if (stableButtonState == HIGH) handleRefill(now);
  }
}

void finishFeedingEvent(uint32_t now) {
  if (!feedingActive) return;
  feedingActive = false;

  float consumedG = feedingStartWeightG - currentWeightG;
  if (consumedG >= MIN_ATE_G) {
    // Exclude the 30-second quiet confirmation period from eating duration.
    uint32_t activeMs = lastWeightChangeMs - feedingStartMs;
    int32_t durationS = (int32_t)(activeMs / 1000UL);
    if (durationS < 1) durationS = 1;

    if (enqueueEvent(durationS, consumedG, 1)) {
      snprintf(lastMessage, sizeof(lastMessage), "ATE %.1f g", consumedG);
    } else {
      setMessage("ATE queue full");
    }
  } else {
    // No NO EATING code exists in the assignment's event format.
    // Show it locally, but do not create a database row.
    setMessage("NO EATING");
  }

  // If the dog is still detected, establish a new baseline so another bout
  // after a 30-second pause can become a separate ATE event.
  presenceCandidateActive = lastPirPresent;
  if (presenceCandidateActive) {
    presenceStartWeightG = currentWeightG;
    presenceStartMs = now;
  }
}

void detectEvents(uint32_t now) {
  if (!IR_ENABLED || !calibrated || !weightInitialized || refillPending) return;

  bool present = digitalRead(IR_PIN) == IR_ACTIVE_LEVEL;
  bool presenceRising = present && !lastPirPresent;
  lastPirPresent = present;

  if (presenceRising && !feedingActive) {
    presenceCandidateActive = true;
    presenceStartWeightG = currentWeightG;
    presenceStartMs = now;
  }

  if (refillCandidateActive &&
      (now - refillCandidateSinceMs) >= REFILL_CANDIDATE_WINDOW_MS) {
    refillCandidateActive = false;
    presenceCandidateActive = present && !feedingActive;
    if (presenceCandidateActive) {
      presenceStartWeightG = currentWeightG;
      presenceStartMs = now;
    }
    setMessage("Refill confirmation expired");
  }

  if (!feedingActive && present && presenceCandidateActive &&
      !refillCandidateActive) {
    float changeG = currentWeightG - presenceStartWeightG;
    if (changeG <= -MIN_ATE_G) {
      feedingActive = true;
      feedingStartWeightG = presenceStartWeightG;
      // Start the duration only once presence and the required weight drop
      // have both been observed.
      feedingStartMs = now;
      lastActivityWeightG = currentWeightG;
      lastWeightChangeMs = now;
      setMessage("Eating detected");
    } else if (changeG >= MIN_REFILL_RISE_G) {
      refillCandidateActive = true;
      refillBaselineWeightG = presenceStartWeightG;
      refillCandidateSinceMs = now;
      setMessage("Refill ready; press button");
    }
  }

  if (feedingActive) {
    if (currentWeightG <= lastActivityWeightG - WEIGHT_ACTIVITY_G) {
      lastActivityWeightG = currentWeightG;
      lastWeightChangeMs = now;
    }
    if ((now - lastWeightChangeMs) >= EATING_STABLE_MS) {
      finishFeedingEvent(now);
    }
  }

  if (!present && !feedingActive) {
    presenceCandidateActive = false;
  }
}

void checkWifi(uint32_t now) {
  if (WiFi.status() == WL_CONNECTED) return;
  if ((int32_t)(now - nextWifiAttemptMs) >= 0) {
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    nextWifiAttemptMs = now + WIFI_RETRY_MS;
  }
}

void uploadNextEvent(uint32_t now) {
  if (WiFi.status() != WL_CONNECTED || saved.queue_count == 0) return;
  if ((now - lastUploadAttemptMs) < UPLOAD_RETRY_MS) return;
  lastUploadAttemptMs = now;

  PendingEvent &event = saved.queue[saved.queue_head];

  // Class-demo setting: TLS encrypts traffic but skips certificate checking.
  // Replace setInsecure() with BearSSL trust-anchor validation for deployment.
  WiFiClientSecure client;
  client.setInsecure();

  HTTPClient http;
  http.setTimeout(6000);
  if (!http.begin(client, DEVICE_API_URL)) return;

  http.addHeader("Content-Type", "application/json");
  http.addHeader("X-Device-Token", DEVICE_TOKEN);
  http.addHeader("Idempotency-Key", event.key);

  char body[128];
  snprintf(body, sizeof(body),
           "{\"duration_s\":%ld,\"ATE_g\":%.2f,\"code\":%d}",
           (long)event.duration_s, (double)event.ate_g, (int)event.code);

  int status = http.POST(body);
  if (status >= 200 && status < 300) {
    int8_t sentCode = event.code;
    removeQueueHead();
    setMessage(sentCode == -1 ? "REFILL uploaded" : "ATE uploaded");
  } else {
    Serial.print("Upload failed, HTTP ");
    Serial.println(status);
    String response = http.getString();
    if (response.length() > 0) Serial.println(response);
  }
  http.end();
}

void processSerialCommand(char *line) {
  if (strcmp(line, "help") == 0) {
    Serial.println("tare        tare with EMPTY bowl on scale");
    Serial.println("cal 348     calibrate with the 348 g mass on the bowl");
    Serial.println("status      print calibration and current weight");
    return;
  }

  if (strcmp(line, "tare") == 0) {
    if (!scale.wait_ready_timeout(1500)) {
      Serial.println("Tare aborted: HX711 is not responding.");
      return;
    }
    Serial.println("Taring. Keep the empty bowl still on the platform.");
    scale.tare(10);
    int32_t previousOffset = saved.tare_offset;
    saved.tare_offset = (int32_t)scale.get_offset();
    if (!saveState()) {
      saved.tare_offset = previousOffset;
      scale.set_offset(previousOffset);
      Serial.println("ERROR: EEPROM did not save the tare offset.");
      return;
    }
    currentWeightG = 0.0f;
    weightInitialized = false;
    Serial.println("Tare offset saved to EEPROM. Calibration factor was preserved.");
    return;
  }

  if (strncmp(line, "cal ", 4) == 0) {
    char *end = nullptr;
    double knownMassG = strtod(line + 4, &end);
    if (end == line + 4 || !isfinite(knownMassG) || knownMassG <= 0.0) {
      Serial.println("Use: cal 348 (with the 348 g mass on the tared bowl)");
      return;
    }
    if (!scale.wait_ready_timeout(1500)) {
      Serial.println("Calibration aborted: HX711 is not responding.");
      return;
    }

    Serial.println("Reading calibration mass. Keep it still on the bowl.");
    double rawDifference = scale.get_value(10);
    if (!isfinite(rawDifference) || fabs(rawDifference) < 1.0) {
      Serial.println("No useful load change detected; check tare and load-cell wiring.");
      return;
    }

    float factor = (float)(rawDifference / knownMassG);
    if (!isfinite(factor) || fabsf(factor) < 0.000001f) {
      Serial.println("Calibration failed.");
      return;
    }

    float previousFactor = saved.calibration_factor;
    bool previouslyCalibrated = calibrated;
    saved.calibration_factor = factor;
    scale.set_scale(factor);
    if (!saveState()) {
      saved.calibration_factor = previousFactor;
      calibrated = previouslyCalibrated;
      scale.set_scale(previouslyCalibrated ? previousFactor : 1.0f);
      Serial.println("ERROR: EEPROM did not save the calibration factor.");
      return;
    }
    calibrated = true;
    currentWeightG = 0.0f;
    weightInitialized = false;
    Serial.print("Calibration factor saved: ");
    Serial.println(factor, 6);
    Serial.println("Calibration is saved in EEPROM. Send status to confirm.");
    Serial.println("Remove the known weight and check for approximately 0 g.");
    return;
  }

  if (strcmp(line, "status") == 0) {
    Serial.print("HX711 ready: ");
    Serial.println(scale.is_ready() ? "yes" : "no");
    Serial.print("Calibrated: ");
    Serial.println(calibrated ? "yes" : "no");
    Serial.print("Calibration factor: ");
    Serial.println(saved.calibration_factor, 6);
    Serial.print("Tare offset: ");
    Serial.println(saved.tare_offset);
    Serial.print("Pending events: ");
    Serial.println(saved.queue_count);
    if (weightInitialized) {
      Serial.print("Weight: ");
      Serial.print(currentWeightG, 1);
      Serial.println(" g");
    }
    return;
  }

  if (line[0] != '\0') Serial.println("Unknown command. Type help.");
}

void handleSerial() {
  while (Serial.available() > 0) {
    char c = (char)Serial.read();
    if (c == '\r') continue;
    if (c == '\n') {
      serialLine[serialLength] = '\0';
      processSerialCommand(serialLine);
      serialLength = 0;
    } else if (serialLength < sizeof(serialLine) - 1) {
      serialLine[serialLength++] = c;
    }
  }
}

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println();
  Serial.println("Smart pet feeder starting.");

  pinMode(EMPTY_LED_PIN, OUTPUT);
  digitalWrite(EMPTY_LED_PIN, LOW);

  pinMode(IR_PIN, INPUT_PULLUP);
  // GPIO16 supports its special internal pull-down mode. Connect the refill
  // button between GPIO16 and 3.3V; pressed reads HIGH, released reads LOW.
  pinMode(REFILL_BUTTON_PIN, INPUT_PULLDOWN_16);

  Wire.begin(OLED_SDA_PIN, OLED_SCL_PIN);
  oledReady = display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDRESS);
  if (oledReady) {
    display.clearDisplay();
    display.display();
  } else {
    Serial.println("OLED not found at address 0x3C.");
  }

  loadState();
  scale.begin(HX_DOUT_PIN, HX_SCK_PIN);
  scale.set_scale(calibrated ? saved.calibration_factor : 1.0f);
  scale.set_offset(saved.tare_offset);

  hxReady = scale.wait_ready_timeout(3000);
  Serial.println(hxReady ? "HX711 found." : "HX711 not responding.");

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  nextWifiAttemptMs = millis() + WIFI_RETRY_MS;

  if (!calibrated) {
    setMessage("Calibration needed");
    Serial.println("First-time setup: place empty bowl, send tare.");
    Serial.println("Then place the 348 g calibration mass and send cal 348.");
    Serial.println("Type help for commands.");
  } else {
    setMessage("Ready");
    Serial.println("Saved calibration loaded.");
  }
  drawOled();
}

void loop() {
  uint32_t now = millis();

  handleSerial();
  checkWifi(now);

  if (hxReady && calibrated &&
      (now - lastWeightMs) >= WEIGHT_PERIOD_MS) {
    lastWeightMs = now;
    updateWeight();
  }

  detectEvents(millis());
  handleRefillButton(millis());
  uploadNextEvent(millis());

  if ((millis() - lastDisplayMs) >= DISPLAY_PERIOD_MS) {
    lastDisplayMs = millis();
    drawOled();
  }

  if (!hxReady && scale.wait_ready_timeout(10)) {
    hxReady = true;
    Serial.println("HX711 connection restored.");
  }
  yield();
}

