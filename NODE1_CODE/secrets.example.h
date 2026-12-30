#pragma once

// #define WIFI_SSID "your network name"
// #define PASSCODE "your six digits"
#ifndef PASSCODE
#error "Configure PASSCODE in your private secrets.h"
#endif
static_assert(sizeof(PASSCODE) == 7, "Use a six-digit quoted PASSCODE");
#define BT_NAME "DoorLock"

// static const uint8_t HUB_MAC[6] = { /* your hub MAC bytes */ };

// ESP-NOW keys: exactly 16 characters each, and identical on all nodes.
// #define ESPNOW_PMK "your private primary key"
// #define ESPNOW_LMK "your private local key"
#if !defined(WIFI_SSID) || !defined(ESPNOW_PMK) || !defined(ESPNOW_LMK)
#error "Configure the network, hub MAC and ESP-NOW keys in your private secrets.h"
#endif
static_assert(sizeof(ESPNOW_PMK) == 17 && sizeof(ESPNOW_LMK) == 17,
              "Use two quoted 16-byte ESP-NOW keys");
