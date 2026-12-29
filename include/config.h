#pragma once
#include <stdint.h>
#if __has_include("secrets.h")
#include "secrets.h"
#else
// Buildable discovery mode. No radio traffic or credentials.
constexpr uint8_t peers[3][6] = {};
constexpr uint8_t keys[3][16] = {};
constexpr char passcode[] = "";
constexpr char panelPassword[] = "";
constexpr int channel = 1;
#define ENABLE_VISION 0
#endif
