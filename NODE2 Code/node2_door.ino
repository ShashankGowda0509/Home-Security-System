// Node 2: door. ESP32 DevKit, Arduino-ESP32 core 3.x. Sleeps until the door or vibration sensor fires.
#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_now.h>
#include <esp_mac.h>
#include <esp_sleep.h>
#include <esp_arduino_version.h>
#include <driver/rtc_io.h>
#include "secrets.h"
#include "protocol.h"

#define PIN_REED GPIO_NUM_33   // to GND: LOW = closed, HIGH = open
#define PIN_VIB  GPIO_NUM_32   // SW-420 DO: HIGH = vibration

const uint64_t HEARTBEAT_US  = 10ULL * 60 * 1000000;
const uint64_t VIB_QUIET_US  = 30ULL * 1000000;   // ignore vibration for this long after reporting it

RTC_DATA_ATTR uint8_t channel = 0;
RTC_DATA_ATTR bool lastOpen = false;

volatile bool sendDone = false, sendOk = false;

#if ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 3, 0)
void onSent(const esp_now_send_info_t *, esp_now_send_status_t status) {
#else
void onSent(const uint8_t *, esp_now_send_status_t status) {
#endif
  sendOk = (status == ESP_NOW_SEND_SUCCESS);
  sendDone = true;
}

void findChannel() {
  int n = WiFi.scanNetworks();
  for (int i = 0; i < n; i++) {
    if (WiFi.SSID(i) == WIFI_SSID) { channel = WiFi.channel(i); break; }
  }
  WiFi.scanDelete();
  if (channel) esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);
}

bool sendMsg(MsgType type) {
  Packet p = { PKT_MAGIC, NODE_DOOR, (uint8_t)type, esp_random() };
  for (int attempt = 0; attempt < 6; attempt++) {
    if (attempt == 3) findChannel();
    sendDone = sendOk = false;
    if (esp_now_send(HUB_MAC, (const uint8_t *)&p, sizeof(p)) == ESP_OK) {
      uint32_t t = millis();
      while (!sendDone && millis() - t < 200) delay(5);
      if (sendOk) { Serial.printf("Sent type %u\n", type); return true; }
    }
    delay(50);
  }
  Serial.println("Hub not reachable");
  return false;
}

void setup() {
  Serial.begin(115200);
  esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
  uint64_t wokeBy = (cause == ESP_SLEEP_WAKEUP_EXT1) ? esp_sleep_get_ext1_wakeup_status() : 0;

  rtc_gpio_deinit(PIN_REED);
  rtc_gpio_deinit(PIN_VIB);
  pinMode(PIN_REED, INPUT_PULLUP);
  pinMode(PIN_VIB, INPUT);
  delay(20);
  bool open = digitalRead(PIN_REED);
  bool shaken = wokeBy & (1ULL << PIN_VIB);

  WiFi.mode(WIFI_STA);
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  Serial.printf("Node 2 MAC %02X:%02X:%02X:%02X:%02X:%02X\n",
                mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  if (channel) esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);
  else findChannel();

  if (esp_now_init() == ESP_OK) {
    esp_now_set_pmk((const uint8_t *)ESPNOW_PMK);
    esp_now_register_send_cb(onSent);
    esp_now_peer_info_t peer = {};
    memcpy(peer.peer_addr, HUB_MAC, 6);
    memcpy(peer.lmk, ESPNOW_LMK, 16);
    peer.encrypt = true;
    peer.ifidx = WIFI_IF_STA;
    esp_now_add_peer(&peer);

    if (open && !lastOpen) sendMsg(MSG_DOOR_OPEN);
    else if (shaken) sendMsg(MSG_VIBRATION);
    else if (cause != ESP_SLEEP_WAKEUP_EXT0) sendMsg(MSG_HEARTBEAT);
  }
  // the door may have opened while we were busy sending
  bool nowOpen = digitalRead(PIN_REED);
  if (nowOpen && !open) sendMsg(MSG_DOOR_OPEN);
  lastOpen = nowOpen;

  // arm the wake sources
  esp_sleep_pd_config(ESP_PD_DOMAIN_RTC_PERIPH, ESP_PD_OPTION_ON);  // keeps the pull-up alive
  rtc_gpio_pullup_en(PIN_REED);
  rtc_gpio_pulldown_dis(PIN_REED);

  uint64_t mask = 0;
  bool vibReady = !shaken && !digitalRead(PIN_VIB);
  if (vibReady) mask |= 1ULL << PIN_VIB;
  if (lastOpen) esp_sleep_enable_ext0_wakeup(PIN_REED, 0);   // wake when it closes
  else mask |= 1ULL << PIN_REED;                             // wake when it opens
  if (mask) esp_sleep_enable_ext1_wakeup(mask, ESP_EXT1_WAKEUP_ANY_HIGH);
  esp_sleep_enable_timer_wakeup(vibReady ? HEARTBEAT_US : VIB_QUIET_US);

  Serial.flush();
  esp_deep_sleep_start();
}

void loop() {}
