// Door node (one ESP32 DevKit): LCD, button, 2 reed switches, vibration, Bluetooth passcode.
// Arduino-ESP32 core 3.x, library "LiquidCrystal I2C", partition scheme Huge APP.
#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_now.h>
#include <esp_mac.h>
#include <esp_random.h>
#include <esp_arduino_version.h>
#include <BluetoothSerial.h>
#include <Preferences.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include "secrets.h"
#include "protocol.h"

const int PIN_BUTTON = 33, PIN_REED1 = 25, PIN_REED2 = 26, PIN_VIB = 32;
const int REED_OPEN = HIGH;   // reed wired GPIO-to-GND: closed door = LOW, open or cut wire = HIGH
const int VIB_ACTIVE = HIGH;

const uint32_t BASE_LOCK_MS   = 60000;    // doubles each time, up to 16 min
const uint32_t BT_IDLE_MS     = 30000;
const uint32_t BT_MAX_MS      = 90000;    // nobody can hog the connection
const uint32_t HOLD_MS        = 1500;     // hold button to arm
const uint32_t ENTRY_MS       = 120000;   // passcode but no door opening: arm again
const uint32_t HEARTBEAT_MS   = 30000;
const uint32_t BACKLIGHT_MS   = 30000;

BluetoothSerial SerialBT;
LiquidCrystal_I2C lcd(0x27, 16, 2);       // try 0x3F if the screen stays blank
Preferences prefs;

bool away = true, leaving = false, expectEntry = false, locked = false, hubOk = true;
bool wasConnected = false, msgOn = false, lightOn = true;
uint8_t fails = 0, pending = 0, failedSends = 0;
uint32_t seqs[8], lockStart, lockMs, leaveStart, entryStart, lastInput, connectedAt;
uint32_t msgStart, lightStart, lastBeat, lastTry, lastVib;
String input;
volatile bool sendDone = false, sendOk = false;
volatile bool doorOpenedFlag = false, doorOpenNow = false, vibFlag = false;

// ---------- sensors: own task, so nothing is missed while radio or LCD is busy ----------
void IRAM_ATTR onVib() { vibFlag = true; }

void sensorTask(void *) {
  uint8_t count = 0;
  bool was = false;                        // so a door already open at power-up counts
  for (;;) {
    bool raw = digitalRead(PIN_REED1) == REED_OPEN || digitalRead(PIN_REED2) == REED_OPEN;
    count = raw ? min(count + 1, 3) : 0;   // 3 readings in a row rejects noise
    bool open = count >= 3;
    if (open && !was) doorOpenedFlag = true;
    was = doorOpenNow = open;
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

// ---------- LCD ----------
void wake() { lightStart = millis(); if (!lightOn) { lcd.backlight(); lightOn = true; } }

void show(const char *l1, const char *l2 = "") {
  lcd.clear();
  lcd.setCursor(0, 0); lcd.print(l1);
  lcd.setCursor(0, 1); lcd.print(l2);
}

void showIdle() {
  msgOn = false;
  if (locked)                    show("Locked", "Please wait");
  else if (SerialBT.hasClient()) show("Enter Password");
  else if (expectEntry)          show("Access granted", "Open door <2min");
  else if (away)                 show("No one in home", hubOk ? "" : "Hub offline");
  else                           show("Welcome", hubOk ? "In Home" : "Hub offline");
}

void showFor(const char *l1, const char *l2 = "") {   // message for 3 s
  wake();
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

void syncChannel() {                       // the hub sits on the router's channel
  int n = WiFi.scanNetworks();
  for (int i = 0; i < n; i++) {
    if (WiFi.SSID(i) == WIFI_SSID) {
      esp_wifi_set_channel(WiFi.channel(i), WIFI_SECOND_CHAN_NONE);
      break;
    }
  }
  WiFi.scanDelete();
}

void queueMsg(MsgType t) {                 // stays queued until delivered
  seqs[t] = esp_random();
  pending |= 1 << t;
  lastTry = 0;
}

bool sendOnce(MsgType t) {
  Packet p = { PKT_MAGIC, NODE_DOOR, (uint8_t)t, (uint8_t)away, seqs[t] };
  for (int i = 0; i < 3; i++) {
    sendDone = sendOk = false;
    if (esp_now_send(HUB_MAC, (const uint8_t *)&p, sizeof(p)) == ESP_OK) {
      uint32_t start = millis();
      while (!sendDone && millis() - start < 200) delay(5);
      if (sendOk) return true;
    }
    delay(30);
  }
  return false;
}

void flushQueue() {
  if (!pending || (lastTry && millis() - lastTry < 2000)) return;
  const MsgType order[] = { MSG_BREAKIN, MSG_OWNER_ARRIVED, MSG_WRONG_CODE,
                            MSG_LEFT_OPEN, MSG_VIBRATION, MSG_HEARTBEAT };
  for (MsgType t : order) {
    if (!(pending & (1 << t))) continue;
    bool ok = sendOnce(t);
    if (ok) { pending &= ~(1 << t); failedSends = 0; }
    else if (++failedSends >= 3) { failedSends = 0; syncChannel(); }
    lastTry = ok ? 0 : millis();
    if (ok != hubOk) { hubOk = ok; if (!msgOn) showIdle(); }
    return;                                // one message per loop
  }
}

// ---------- modes ----------
void saveAway(bool v) { away = v; prefs.putBool("away", v); }

void arm() {
  saveAway(true);
  expectEntry = false;
  leaving = true;
  leaveStart = millis();
  queueMsg(MSG_HEARTBEAT);                 // carries the new mode to the hub
  showFor("Outside Home", "Armed in 30 s");
}

void disarm() {
  expectEntry = away && !doorOpenNow;
  entryStart = millis();
  leaving = false;
  saveAway(false);
  pending &= ~((1 << MSG_LEFT_OPEN) | (1 << MSG_VIBRATION));
  queueMsg(MSG_OWNER_ARRIVED);
}

// ---------- passcode ----------
void startLock() {
  locked = true;
  lockStart = millis();
  lockMs = BASE_LOCK_MS << min(fails / 3 - 1, 4);
}

void checkCode(String code) {
  code.trim();
  if (code.length() == 0) return;
  if (locked) { SerialBT.println("Locked. Please wait."); return; }

  if (code == PASSCODE) {
    fails = 0;
    prefs.putUChar("fails", 0);
    disarm();
    SerialBT.println("Access granted. Owner arrived.");
    showFor("Access granted", "Owner arrived");
    return;
  }
  if (++fails > 30) fails = 15;
  prefs.putUChar("fails", fails);
  if (fails % 3 == 0) {
    startLock();
    queueMsg(MSG_WRONG_CODE);
    SerialBT.println("Too many attempts. Locked.");
    showIdle();
  } else {
    SerialBT.printf("Wrong password. %d left.\n", 3 - fails % 3);
    showFor("Wrong password");
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  pinMode(PIN_REED1, INPUT_PULLUP);
  pinMode(PIN_REED2, INPUT_PULLUP);
  pinMode(PIN_VIB, INPUT);
  attachInterrupt(digitalPinToInterrupt(PIN_VIB), onVib, RISING);
  lcd.init();
  lcd.backlight();

  prefs.begin("door", false);
  away = prefs.getBool("away", true);
  fails = prefs.getUChar("fails", 0);
  if (fails && fails % 3 == 0) startLock();    // power cycling does not clear a lockout
  xTaskCreate(sensorTask, "sensors", 2048, NULL, 2, NULL);

  WiFi.mode(WIFI_STA);                     // leave modem sleep on: needed with Bluetooth
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  Serial.printf("Door node MAC %02X:%02X:%02X:%02X:%02X:%02X\n",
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
  queueMsg(MSG_HEARTBEAT);
  wake();
  showIdle();
}

void loop() {
  uint32_t now = millis();

  // button: hold to leave the house
  static bool held = false, handled = false;
  static uint32_t pressAt = 0;
  if (digitalRead(PIN_BUTTON) == LOW) {
    if (!held) { held = true; pressAt = now; wake(); }
    else if (!handled && now - pressAt > HOLD_MS) {
      handled = true;
      if (!away) arm(); else showFor("Already armed");
    }
  } else held = handled = false;

  // Bluetooth
  bool connected = SerialBT.hasClient();
  if (connected != wasConnected) {
    wasConnected = connected;
    input = "";
    lastInput = connectedAt = millis();
    wake();
    showIdle();
    if (connected) SerialBT.println("Enter Password");
  }
  while (SerialBT.available()) {
    char c = SerialBT.read();
    lastInput = millis();
    if (c == '\n' || c == '\r') { checkCode(input); input = ""; }
    else if (input.length() < 16) input += c;
  }
  if (input.length() && millis() - lastInput > 1000) { checkCode(input); input = ""; }
  if (connected && (millis() - lastInput > BT_IDLE_MS || millis() - connectedAt > BT_MAX_MS)) {
    SerialBT.disconnect();
    lastInput = connectedAt = millis();
  }

  // door
  now = millis();
  if (doorOpenedFlag) {
    doorOpenedFlag = false;
    if (expectEntry) { expectEntry = false; showFor("Welcome", "In Home"); }
    else if (away && !leaving) { queueMsg(MSG_BREAKIN); showFor("ALERT", "Door opened"); }
  }
  if (leaving && now - leaveStart > EXIT_DELAY_MS) {
    leaving = false;
    vibFlag = false;
    if (doorOpenNow) queueMsg(MSG_LEFT_OPEN);
  }
  if (expectEntry && now - entryStart > ENTRY_MS) arm();
  if (vibFlag) {
    vibFlag = false;
    if (away && !leaving && now > 5000 && (!lastVib || now - lastVib > 30000)) {
      lastVib = now;
      queueMsg(MSG_VIBRATION);
    }
  }

  // timers and radio
  if (locked && millis() - lockStart > lockMs) { locked = false; showIdle(); }
  if (msgOn && millis() - msgStart > 3000) showIdle();
  if (lightOn && !connected && millis() - lightStart > BACKLIGHT_MS) { lcd.noBacklight(); lightOn = false; }
  if (millis() - lastBeat > HEARTBEAT_MS) { lastBeat = millis(); queueMsg(MSG_HEARTBEAT); }
  flushQueue();
  delay(10);
}