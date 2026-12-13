#include <WiFi.h>

#include "display_handler.h"
#include "wifi_handler.h"
#include "error_handler.h"

#include "secrets.h"

// Credentials defined in secrets.h
const String ssid = WIFI_SSID;
const String password = WIFI_PASSWORD;


static unsigned long lastReconnectAttempt = 0;
static unsigned long wifiDownSince = 0;

void setupWiFi() {
  WiFi.mode(WIFI_STA);
  WiFi.persistent(false);
  WiFi.setAutoReconnect(true);
  WiFi.setSleep(false);
  WiFi.begin(ssid, password);
}

// Call every loop(); never blocks
void maintainWiFi() {
  unsigned long now = millis();
  if (WiFi.status() == WL_CONNECTED) {
    wifiDownSince = 0;
    return;
  }
  if (wifiDownSince == 0) wifiDownSince = now;

  if (now - lastReconnectAttempt > 20000) {   // retry every 20 s
    lastReconnectAttempt = now;
    WiFi.disconnect();
    WiFi.begin(ssid, password);
  }
  if (now - wifiDownSince > 10UL * 60 * 1000) {  // down for 10 min -> reboot
    ESP.restart();
  }
}