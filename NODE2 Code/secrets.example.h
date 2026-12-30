#pragma once

#define WIFI_SSID "YOUR_WIFI_SSID"

static const uint8_t HUB_MAC[6] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

// ESP-NOW keys: exactly 16 characters each, and identical on all nodes.
#define ESPNOW_PMK "CHANGE_ME_PMK_16"
#define ESPNOW_LMK "CHANGE_ME_LMK_16"
