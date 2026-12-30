#pragma once

// Wi-Fi (2.4 GHz only)
#define WIFI_SSID "YOUR_WIFI_SSID"
#define WIFI_PASS "YOUR_WIFI_PASSWORD"

// Groq API
#define GROQ_KEY "YOUR_GROQ_API_KEY"

// Adafruit IO
#define AIO_USER "YOUR_AIO_USERNAME"
#define AIO_KEY "YOUR_AIO_KEY"

// Fill in the MAC addresses printed by each node at boot.
static const uint8_t NODE1_MAC[6] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x01};
static const uint8_t NODE2_MAC[6] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x02};

// ESP-NOW keys: exactly 16 characters each, and identical on all nodes.
#define ESPNOW_PMK "CHANGE_ME_PMK_16"
#define ESPNOW_LMK "CHANGE_ME_LMK_16"
