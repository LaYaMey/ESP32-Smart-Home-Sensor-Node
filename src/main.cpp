#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <time.h>
#include <Preferences.h>

#include <HTTPClient.h>
#include <Adafruit_SHT4x.h>

#include "error_handler.h"
#include "api_handler.h"
#include "time_handler.h"
#include "wifi_handler.h"
#include "display_handler.h"

#include <esp_task_wdt.h>


// Server Address or Domain
const String server_domain = "orangepi5.local";

// Measurement interval in seconds
const int c_interval_seconds = 5 * 60;  // 5 minutes
int lastPostInterval = -1;

const int c_time_sync_interval = 3*60*60; // 3 h
const int c_syncOffset = c_interval_seconds/5;
int lastTimeSyncInterval = 0;

// Loop interval in ms
const unsigned long c_loop_interval_ms = 250; 

// Button Pin for switching display view
constexpr gpio_num_t C_BUTTON_PIN = GPIO_NUM_8;

// I2C pins
#define I2C_SDA 35
#define I2C_SCL 33

// Analog sensor pin
const int c_analogPin = 1;

// SHT40 sensor
Adafruit_SHT4x sht4 = Adafruit_SHT4x();

volatile bool buttonPressed = false;
volatile DisplayMode currentDisplayMode = MODE_TIME;

unsigned long lastButtonPress = 0;  // Time of last accepted press
const unsigned long c_debounceDelay = 1000; // 1 second

void IRAM_ATTR onButtonPressISR() {
  buttonPressed = true;
}

// Add Buffers for values
const int C_BUFFER_SIZE = 11;
float tempBuffer[C_BUFFER_SIZE] = {0};
float humidityBuffer[C_BUFFER_SIZE] = {0};
float soilBuffer[C_BUFFER_SIZE] = {0};
int bufferIndex = 0;
bool bufferFilled = false;

// Insert value into a buffer at current index
void insertIntoBuffer(float buffer[], float value) {
  buffer[bufferIndex] = value;
}

// Copy, sort, and return median
float getMedian(float buffer[]) {
  float temp[C_BUFFER_SIZE];
  int count = bufferFilled ? C_BUFFER_SIZE : bufferIndex;
  for (int i = 0; i < count; i++) temp[i] = buffer[i];

  // Simple bubble sort (efficient enough for 7 values)
  for (int i = 0; i < count - 1; i++) {
    for (int j = 0; j < count - i - 1; j++) {
      if (temp[j] > temp[j + 1]) {
        float t = temp[j];
        temp[j] = temp[j + 1];
        temp[j + 1] = t;
      }
    }
  }
  return temp[count / 2];
}

constexpr uint32_t C_WDT_TIMEOUT_S = 60;   // must be longer than your longest legit blocking call

void setupWatchdog() {
    esp_task_wdt_init(C_WDT_TIMEOUT_S, true);
    esp_task_wdt_add(NULL);
}

unsigned long lastSuccessfulPost = 0;
const unsigned long C_MAX_NO_POST_MS = 3 * 1000 * c_interval_seconds;  // 3 missed intervals


//void IRAM_ATTR onButtonPressISR() {
//  currentDisplayMode = static_cast<DisplayMode>((currentDisplayMode + 1) % NUM_DISPLAY_MODES);
//}


void setup() {
  pinMode(C_BUTTON_PIN, INPUT);  // Button active LOW assumed
  attachInterrupt(digitalPinToInterrupt(C_BUTTON_PIN), onButtonPressISR, RISING);

  Wire.begin(I2C_SDA, I2C_SCL);
  setupBlinkLed();
  setupDisplay();
  displayMessage("Starting...");

  setupWiFi();
  unsigned long startWifiAttempt = millis();

  // SHT40 init
  if (!sht4.begin(&Wire)) {
    displayMessage("SHT40 not found");
    delay(2000);
    signalError(SENSOR_ERROR);
  }
  sht4.setHeater(SHT4X_NO_HEATER);
  displayMessage("SHT40 initiated");
   
  while (WiFi.status() != WL_CONNECTED && millis() - startWifiAttempt < 15000) delay(250);

  if (WiFi.status() == WL_CONNECTED) {
    syncTime();
  }

  IPAddress server_ip = mDNSResolveIP(server_domain);

  static ApiConfig apiConfig = {
    server_ip.toString(),             // FastAPI serverIP
    "esp_1_larsisZimmer"          // Sensor tag 
  };  
  setApiConfig(apiConfig);
  setupWatchdog();
}

void loop() {
  unsigned long loopStart = millis();

  esp_task_wdt_reset();
  if (millis() - lastSuccessfulPost > C_MAX_NO_POST_MS) {
    ESP.restart();
  }

  // Always measure sensors
  sensors_event_t humidityRaw, tempRaw;
  sht4.getEvent(&humidityRaw, &tempRaw);
  float rawValueRaw = analogRead(c_analogPin);

  // Insert values into buffers
  insertIntoBuffer(tempBuffer, tempRaw.temperature);
  insertIntoBuffer(humidityBuffer, humidityRaw.relative_humidity);
  insertIntoBuffer(soilBuffer, rawValueRaw);

  // Advance index and wrap
  bufferIndex++;
  if (bufferIndex >= C_BUFFER_SIZE) {
    bufferIndex = 0;
    bufferFilled = true;
  }

  // Calculate median values
  float tempMedian = getMedian(tempBuffer);
  float humidityMedian = getMedian(humidityBuffer);
  float soilMedian = getMedian(soilBuffer);

  maintainWiFi();

  time_t now;
  getUnixTimestamp(&now);
  int currentInterval = now / c_interval_seconds;

  if (currentInterval != lastPostInterval) {
    bool ok = postSensorData(tempMedian, "temperature", "sensornumber", "1");
    ok &= postSensorData(humidityMedian, "humidity", "sensornumber", "1");
    ok &= postSensorData(soilMedian, "soilmoisture", "sensornumber", "1");
    if (ok) lastSuccessfulPost = millis();

    lastPostInterval = currentInterval;
  }

  int currentTimeSyncInterval = (now-c_syncOffset) / c_time_sync_interval;

  if (currentTimeSyncInterval != lastTimeSyncInterval) {
    attemptResyncTime();
    lastTimeSyncInterval = currentTimeSyncInterval;
  }

  if (buttonPressed) {
    unsigned long nowMillis = millis();
    if (nowMillis - lastButtonPress >= c_debounceDelay) {
      currentDisplayMode = static_cast<DisplayMode>((currentDisplayMode + 1) % NUM_DISPLAY_MODES);
      lastButtonPress = nowMillis;
    }
    buttonPressed = false;  // Always clear flag
  }
  updateDisplay(currentDisplayMode, humidityMedian, tempMedian, now);  // If you modify display handler
  // Wait until 250ms from loop start has passed
  unsigned long elapsed = millis() - loopStart;
  if (elapsed < c_loop_interval_ms) {
    delay(c_loop_interval_ms - elapsed);
  }
}






