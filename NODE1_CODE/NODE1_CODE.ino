// Node 1: outside door. Original ESP32 DevKit, Arduino-ESP32 core 3.x.
// Libraries: "LiquidCrystal I2C". Partition scheme: Huge APP.
#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_now.h>
#include <esp_mac.h>
#include <esp_arduino_version.h>
#include <BluetoothSerial.h>
#include <Preferences.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include "secrets.h"
#include "protocol.h"

const int PIN_BUTTON = 33;                 // to GND
const uint32_t LOCKOUT_MS   = 60000;
const uint32_t IDLE_KICK_MS = 60000;       // drop a silent Bluetooth client
const uint32_t HEARTBEAT_MS = 10UL * 60 * 1000;
const uint8_t  MAX_TRIES    = 3;

BluetoothSerial SerialBT;
LiquidCrystal_I2C lcd(0x27, 16, 2);        // try 0x3F if the screen stays blank
Preferences prefs;

bool away = false, wasConnected = false, locked = false;
uint8_t fails = 0;
uint32_t lockStart, lastInput, lastBeat, msgStart;
bool msgOn = false;
String input;
volatile bool sendDone = false, sendOk = false;

// ---------- LCD ----------
void show(const char *l1, const char *l2 = "") {
  lcd.clear();
  lcd.setCursor(0, 0); lcd.print(l1);
  lcd.setCursor(0, 1); lcd.print(l2);
}

void showIdle() {
  msgOn = false;
  if (locked)                  show("Locked", "Wait 1 minute");
  else if (SerialBT.hasClient()) show("Enter Password");
  else if (away)               show("No one in home");
  else                         show("Welcome", "In Home");
}

void showFor(const char *l1, const char *l2 = "") {   // message for 3 s
  show(l1, l2);
  msgOn = true;
  msgStart = millis();
}

// ---------- ESP-NOW ----------
#if ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 3, 0)
void onSent(const esp_now_send_info_t *, esp_now_send_status_t status) {
#else
void onSent(const uint8_t *, esp_now_send_status_t status) {
#endif
  sendOk = (status == ESP_NOW_SEND_SUCCESS);
  sendDone = true;
}

// The hub sits on the router's channel, so find it by scanning
void syncChannel() {
  int n = WiFi.scanNetworks();
  for (int i = 0; i < n; i++) {
    if (WiFi.SSID(i) == WIFI_SSID) {
      esp_wifi_set_channel(WiFi.channel(i), WIFI_SECOND_CHAN_NONE);
      Serial.printf("Channel %d\n", (int)WiFi.channel(i));
      break;
    }
  }
  WiFi.scanDelete();
}

bool sendMsg(MsgType type) {
  Packet p = { PKT_MAGIC, NODE_OUTSIDE, (uint8_t)type, esp_random() };
  for (int attempt = 0; attempt < 6; attempt++) {
    if (attempt == 3) syncChannel();       // router may have changed channel
    sendDone = sendOk = false;
    if (esp_now_send(HUB_MAC, (const uint8_t *)&p, sizeof(p)) == ESP_OK) {
      uint32_t t = millis();
      while (!sendDone && millis() - t < 200) delay(5);
      if (sendOk) return true;
    }
    delay(50);
  }
  Serial.println("Hub not reachable");
  return false;
}

void setAway(bool v) {
  away = v;
  prefs.putBool("away", away);
}

// ---------- passcode ----------
void checkCode(String code) {
  code.trim();
  if (code.length() == 0) return;
  if (locked) { SerialBT.println("Locked. Wait 1 minute."); return; }

  if (code == PASSCODE) {
    fails = 0;
    prefs.putUChar("fails", 0);
    if (sendMsg(MSG_AUTH_OK) && sendMsg(MSG_MODE_HOME)) {
      setAway(false);
      SerialBT.println("Access granted. In Home mode.");
      showFor("Access granted", "In Home");
    } else {
      SerialBT.println("Hub offline. Do NOT open yet; try again.");
      showFor("Hub offline", "Try again");
    }
    return;
  }

  fails++;
  prefs.putUChar("fails", fails);
  if (fails >= MAX_TRIES) {
    locked = true;
    lockStart = millis();
    SerialBT.println("Too many attempts. Locked.");
    showIdle();
    sendMsg(MSG_AUTH_LOCKOUT);
  } else {
    SerialBT.printf("Wrong password. %d left.\n", MAX_TRIES - fails);
    showFor("Wrong password");
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  lcd.init();
  lcd.backlight();

  prefs.begin("door", false);
  away = prefs.getBool("away", false);
  fails = prefs.getUChar("fails", 0);
  if (fails >= MAX_TRIES) { locked = true; lockStart = millis(); }  // reboot does not clear lockout

  WiFi.mode(WIFI_STA);   // leave modem sleep on: required alongside Bluetooth
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  Serial.printf("Node 1 MAC %02X:%02X:%02X:%02X:%02X:%02X\n",
                mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  syncChannel();

  if (esp_now_init() != ESP_OK) ESP.restart();
  esp_now_set_pmk((const uint8_t *)ESPNOW_PMK);
  esp_now_register_send_cb(onSent);
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, HUB_MAC, 6);
  memcpy(peer.lmk, ESPNOW_LMK, 16);
  peer.encrypt = true;
  peer.ifidx = WIFI_IF_STA;
  esp_now_add_peer(&peer);

  SerialBT.begin(BT_NAME);
  sendMsg(MSG_HEARTBEAT);
  lastBeat = millis();
  showIdle();
}

void loop() {
  // button: leaving the house
  static bool lastBtn = HIGH;
  static uint32_t btnAt = 0;
  bool btn = digitalRead(PIN_BUTTON);
  if (btn != lastBtn && millis() - btnAt > 50) {
    btnAt = millis();
    lastBtn = btn;
    if (btn == LOW) {
      if (sendMsg(MSG_MODE_AWAY)) { setAway(true); showFor("Outside Home", "Armed in 60 s"); }
      else showFor("Hub offline", "Not armed");
    }
  }

  // Bluetooth connect / disconnect
  bool connected = SerialBT.hasClient();
  if (connected != wasConnected) {
    wasConnected = connected;
    input = "";
    lastInput = millis();
    showIdle();
    if (connected) SerialBT.println("Enter Password");
  }

  // passcode input, with or without a newline from the app
  while (SerialBT.available()) {
    char c = SerialBT.read();
    lastInput = millis();
    if (c == '\n' || c == '\r') { checkCode(input); input = ""; }
    else if (input.length() < 16) input += c;
  }
  if (input.length() && millis() - lastInput > 1000) { checkCode(input); input = ""; }

  if (connected && millis() - lastInput > IDLE_KICK_MS) { SerialBT.disconnect(); lastInput = millis(); }

  if (locked && millis() - lockStart > LOCKOUT_MS) {
    locked = false;
    fails = 0;
    prefs.putUChar("fails", 0);
    showIdle();
  }
  if (msgOn && millis() - msgStart > 3000) showIdle();

  if (millis() - lastBeat > HEARTBEAT_MS) { lastBeat = millis(); sendMsg(MSG_HEARTBEAT); }
  delay(10);
}