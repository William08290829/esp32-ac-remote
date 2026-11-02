// secrets.example.h — credentials template (committed to git; keep placeholders only)
//
// Usage:
//   1. Copy this file to secrets.h in the same folder
//   2. Fill in your real values in secrets.h
//   3. secrets.h is listed in .gitignore and will never be committed
#pragma once

// ---- Blynk (copy from Blynk Console: Device Info -> Firmware Configuration) ----
#define BLYNK_TEMPLATE_ID   "TMPLxxxxxxxxx"
#define BLYNK_TEMPLATE_NAME "AC Controller"
#define BLYNK_AUTH_TOKEN    "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"

// ---- WiFi (the ESP32 only supports 2.4 GHz) ----
#define WIFI_SSID  "your-wifi-ssid"
#define WIFI_PASS  "your-wifi-password"

// ---- Adafruit IO (key icon at the top right: "My Key") ----
#define AIO_USERNAME  "your-adafruit-username"
#define AIO_KEY       "aio_xxxxxxxxxxxxxxxxxxxxxxxxxxxx"
