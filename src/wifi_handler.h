#ifndef WIFI_HANDLER_H
#define WIFI_HANDLER_H

#include <WiFi.h>

// Function to start WiFi connection process
void setupWiFi();
void maintainWiFi(); 

// Global flag to check WiFi connection status
extern bool wifiConnected;

#endif // WIFI_HANDLER_H
