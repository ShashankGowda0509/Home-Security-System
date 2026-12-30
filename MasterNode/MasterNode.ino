// Node 3 hub: AI Thinker ESP32-CAM. Needs Arduino-ESP32 core 3.x and ArduinoJson 7.
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <esp_now.h>
#include <Preferences.h>
#include <ArduinoJson.h>
#include "esp_camera.h"
#include "img_converters.h"   // frame2jpg()
#include "mbedtls/base64.h"
#include "secrets.h"
#include "protocol.h"

// ---------- pins ----------
const int PIN_PIR = 14, PIN_SOUND = 13, PIN_BUZZER = 15, PIN_BUTTON = 12, PIN_FLASH = 4;

// ---------- timing (ms) ----------
const uint32_t SESSION_MS        = 5UL * 60 * 1000;
const uint32_t NORMAL_SHOT_MS    = 30000;
const uint32_t INTRUSION_SHOT_MS = 10000;
const uint32_t ALARM_MS          = 60000;
const uint32_t ENTRY_WINDOW_MS   = 30000;  // passcode -> door must open within this
const uint32_t EXIT_DELAY_MS     = 60000;  // time to leave after selecting Away
const uint32_t PIR_WARMUP_MS     = 60000;
const uint32_t PERSON_ALERT_GAP  = 60000;
const uint32_t NODE_SILENT_MS    = 25UL * 60 * 1000;
const uint32_t TRIGGER_PHOTO_GAP = 15000;  // least time between motion/noise photos

// ---------- options ----------
const bool HOME_UPLOADS = false;  // true = also send photos to Groq in Home mode (uses up daily quota)
const bool SEND_PHOTO   = true;   // push evidence photo to the "intruder-photo" feed

// ---------- shared between tasks ----------
struct Shot   { bool away; };
struct Result { bool person; bool away; };
struct Alert  { char text[100]; };
QueueHandle_t rxQ, shotQ, resultQ, alertQ;

// ---------- state (owned by loop) ----------
Preferences prefs;
bool away = true;
bool sessionOn = false, intrusion = false, muted = false, alarmOn = false, authOn = false, exitOn = false;
uint32_t sessionStart, shotAt, alarmStart, authStart, exitStart, lastPersonAlert, buzzerOffAt;
uint32_t lastSeen[3] = {0}, lastSeq[3] = {0};
bool silentReported[3] = {false};
volatile bool soundFlag = false;
volatile bool photoWanted = false;   // motion or noise: send a photo now

void IRAM_ATTR onSound() { soundFlag = true; }

void notify(const char *msg) {
  Alert a;
  strlcpy(a.text, msg, sizeof(a.text));
  Serial.printf("[ALERT] %s\n", a.text);
  if (xQueueSend(alertQ, &a, 0) != pdTRUE) Serial.println("Alert queue full");
}

void setAlarm(bool on) {
  if (on && (muted || !away)) return;
  if (!on && alarmOn) buzzerOffAt = millis();
  alarmOn = on;
  alarmStart = millis();
  digitalWrite(PIN_BUZZER, on);   // active buzzer assumed
}

void startSession(const char *why, bool isIntrusion = false) {
  if (sessionOn && !(isIntrusion && !intrusion)) return;  // only an intrusion restarts a session
  if (!sessionOn) muted = false;
  sessionOn = true;
  intrusion = isIntrusion;
  sessionStart = millis();
  shotAt = millis() - SESSION_MS;  // first photo immediately
  Serial.printf("Session start: %s\n", why);
}

void stopAll() {
  setAlarm(false);
  sessionOn = intrusion = muted = false;
}

void setMode(bool newAway) {
  away = newAway;
  prefs.putBool("away", away);
  stopAll();
  authOn = false;
  exitOn = away;
  exitStart = millis();
  notify(away ? "Mode: Outside Home (armed in 60 s)" : "Mode: In Home");
}

// ---------- ESP-NOW ----------
void onRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  if (len != sizeof(Packet)) return;
  Packet p;
  memcpy(&p, data, sizeof(p));
  if (p.magic != PKT_MAGIC) return;
  bool from1 = !memcmp(info->src_addr, NODE1_MAC, 6) && p.node == NODE_OUTSIDE;
  bool from2 = !memcmp(info->src_addr, NODE2_MAC, 6) && p.node == NODE_DOOR;
  if (from1 || from2) xQueueSend(rxQ, &p, 0);
}

void handlePacket(const Packet &p) {
  uint8_t n = p.node;
  if (p.seq == lastSeq[n]) return;   // duplicate
  lastSeq[n] = p.seq;
  lastSeen[n] = millis();
  silentReported[n] = false;
  bool fromDoor = (n == NODE_DOOR);
  Serial.printf("From node %u: message type %u\n", n, p.type);

  switch (p.type) {
    case MSG_AUTH_OK:
      if (fromDoor) break;
      if (away) setMode(false);   // correct passcode disarms
      else stopAll();
      authOn = true;              // set AFTER setMode(), which clears it
      authStart = millis();
      Serial.println("Passcode OK");
      break;
    case MSG_AUTH_LOCKOUT:
      if (fromDoor) break;
      notify("3 wrong passcodes at the door");
      if (away) startSession("lockout");
      break;
    case MSG_MODE_HOME: if (!fromDoor && away) setMode(false); break;
    case MSG_MODE_AWAY: if (!fromDoor && !away) setMode(true); break;  // never restart the exit delay
    case MSG_DOOR_OPEN:
      if (!fromDoor) break;
      if (authOn) {
        authOn = false;
        notify("Authorised entry");
      } else if (exitOn) {
        Serial.println("Door open during exit delay");
      } else if (away) {
        muted = false;
        setAlarm(true);
        notify("INTRUDER: door opened without passcode");
        startSession("door", true);
      } else {
        Serial.println("Door opened (In Home, no alarm)");
        startSession("door");
      }
      break;
    case MSG_VIBRATION:
      if (fromDoor && !authOn && !exitOn) startSession("vibration");
      break;
  }
}

// ---------- camera ----------
bool initCamera() {
  camera_config_t c = {};
  c.pin_pwdn = 32; c.pin_reset = -1; c.pin_xclk = 0;
  c.pin_sccb_sda = 26; c.pin_sccb_scl = 27;
  c.pin_d7 = 35; c.pin_d6 = 34; c.pin_d5 = 39; c.pin_d4 = 36;
  c.pin_d3 = 21; c.pin_d2 = 19; c.pin_d1 = 18; c.pin_d0 = 5;
  c.pin_vsync = 25; c.pin_href = 23; c.pin_pclk = 22;
  c.xclk_freq_hz = 20000000;
  c.ledc_timer = LEDC_TIMER_0;
  c.ledc_channel = LEDC_CHANNEL_0;
  c.pixel_format = PIXFORMAT_JPEG;
  c.frame_size = FRAMESIZE_VGA;
  c.jpeg_quality = 12;
  c.fb_count = 2;
  c.fb_location = CAMERA_FB_IN_PSRAM;
  c.grab_mode = CAMERA_GRAB_LATEST;
  if (esp_camera_init(&c) != ESP_OK) {
    // sensor without hardware JPEG: capture RGB565 and convert in software
    c.pixel_format = PIXFORMAT_RGB565;
    if (esp_camera_init(&c) != ESP_OK) return false;
  }
  Serial.printf("Camera sensor PID 0x%04X, %s\n", esp_camera_sensor_get()->id.PID,
                c.pixel_format == PIXFORMAT_JPEG ? "hardware JPEG" : "software JPEG");
  return true;
}

// ---------- cloud (runs in its own task) ----------
// Builds head + base64(jpeg) + tail in PSRAM
char *wrapImage(const camera_fb_t *fb, const char *head, const char *tail, size_t &outLen) {
  size_t need = 0, used = 0, h = strlen(head), t = strlen(tail);
  mbedtls_base64_encode(NULL, 0, &need, fb->buf, fb->len);
  char *body = (char *)ps_malloc(h + need + t + 1);
  if (!body) return NULL;
  memcpy(body, head, h);
  mbedtls_base64_encode((unsigned char *)body + h, need, &used, fb->buf, fb->len);
  memcpy(body + h + used, tail, t + 1);
  outLen = h + used + t;
  return body;
}

bool aioPost(const char *feed, uint8_t *body, size_t len) {
  WiFiClientSecure tls;
  tls.setInsecure();   // prototype: server certificate is not verified
  HTTPClient http;
  String url = String("https://io.adafruit.com/api/v2/") + AIO_USER + "/feeds/" + feed + "/data";
  if (!http.begin(tls, url)) return false;
  http.addHeader("Content-Type", "application/json");
  http.addHeader("X-AIO-Key", AIO_KEY);
  int code = http.POST(body, len);
  if (code != 200) Serial.printf("Adafruit %s: HTTP %d\n", feed, code);
  http.end();
  return code == 200;
}

// takes a fresh picture; img points at JPEG data until releasePhoto()
bool takePhoto(camera_fb_t *&fb, camera_fb_t &img, uint8_t *&jpg) {
  jpg = NULL;
  fb = esp_camera_fb_get();                 // discard the stale frame
  if (fb) esp_camera_fb_return(fb);
  fb = esp_camera_fb_get();
  if (!fb) { Serial.println("Capture failed"); return false; }
  img = *fb;
  if (fb->format != PIXFORMAT_JPEG) {
    size_t jpgLen = 0;
    if (!frame2jpg(fb, 80, &jpg, &jpgLen)) {
      Serial.println("JPEG conversion failed");
      esp_camera_fb_return(fb);
      return false;
    }
    img.buf = jpg;
    img.len = jpgLen;
  }
  return true;
}

void releasePhoto(camera_fb_t *fb, uint8_t *jpg) {
  free(jpg);
  esp_camera_fb_return(fb);
}

bool sendPhoto(const camera_fb_t *img) {
  size_t len;
  char *body = wrapImage(img, "{\"value\":\"", "\"}", len);
  if (!body) return false;
  bool ok = aioPost("intruder-photo", (uint8_t *)body, len);
  if (ok) Serial.printf("Photo sent to Adafruit (%u bytes)\n", (unsigned)len);
  free(body);
  return ok;
}

uint32_t groqPausedUntil = 0;

// returns 1 = person, 0 = nobody, -1 = check failed
int askGroq(const camera_fb_t *fb) {
  if ((int32_t)(millis() - groqPausedUntil) < 0) return -1;
  const char *head =
    "{\"model\":\"qwen/qwen3.8-27b\",\"reasoning_effort\":\"none\",\"temperature\":0,"
    "\"max_completion_tokens\":10,\"stream\":false,\"messages\":[{\"role\":\"user\",\"content\":["
    "{\"type\":\"text\",\"text\":\"Home security camera. Is a real human, even partly, visible? "
    "Ignore people on screens, posters or photos. Reply with only YES or NO.\"},"
    "{\"type\":\"image_url\",\"image_url\":{\"url\":\"data:image/jpeg;base64,";
  size_t len;
  char *body = wrapImage(fb, head, "\"}}]}]}", len);
  if (!body) return -1;

  int result = -1;
  WiFiClientSecure tls;
  tls.setInsecure();
  HTTPClient http;
  http.setTimeout(15000);
  if (http.begin(tls, "https://api.groq.com/openai/v1/chat/completions")) {
    http.addHeader("Content-Type", "application/json");
    http.addHeader("Authorization", String("Bearer ") + GROQ_KEY);
    const char *keep[] = {"retry-after"};
    http.collectHeaders(keep, 1);
    int code = http.POST((uint8_t *)body, len);
    if (code == 200) {
      JsonDocument doc;
      if (!deserializeJson(doc, http.getString())) {
        String ans = doc["choices"][0]["message"]["content"] | "";
        ans.trim();
        ans.toUpperCase();
        if (ans.startsWith("YES")) result = 1;
        else if (ans.startsWith("NO")) result = 0;
        Serial.printf("Groq: %s\n", ans.c_str());
      }
    } else {
      Serial.printf("Groq HTTP %d\n", code);
      if (code == 429) {
        long wait = http.header("retry-after").toInt();
        groqPausedUntil = millis() + (wait > 0 ? wait : 30) * 1000UL;
      }
    }
    http.end();
  }
  free(body);
  return result;
}

void cloudTask(void *) {
  Alert a;
  Shot s;
  uint32_t lastPhoto = 0, lastReconnect = 0;
  for (;;) {
    if (WiFi.status() != WL_CONNECTED) {
      if (millis() - lastReconnect > 15000) { WiFi.reconnect(); lastReconnect = millis(); }
      vTaskDelay(pdMS_TO_TICKS(500));
      continue;
    }
    // alerts first; an alert stays queued until it is delivered
    if (xQueuePeek(alertQ, &a, 0) == pdTRUE) {
      JsonDocument doc;
      doc["value"] = a.text;
      String body;
      serializeJson(doc, body);
      if (aioPost("intruder-alert", (uint8_t *)body.c_str(), body.length())) xQueueReceive(alertQ, &a, 0);
      else vTaskDelay(pdMS_TO_TICKS(5000));
    }
    camera_fb_t *fb;
    camera_fb_t img;
    uint8_t *jpg;

    // motion / loud noise: upload straight away, no AI check needed
    if (photoWanted) {
      photoWanted = false;
      if (takePhoto(fb, img, jpg)) {
        if (sendPhoto(&img)) lastPhoto = millis();
        releasePhoto(fb, jpg);
      }
    }

    // session shots: ask the AI whether a person is there
    if (xQueueReceive(shotQ, &s, pdMS_TO_TICKS(200)) == pdTRUE) {
      if (!(s.away || HOME_UPLOADS)) continue;
      if (!takePhoto(fb, img, jpg)) continue;
      Result r = { askGroq(&img) == 1, s.away };
      if (r.person) {
        xQueueSend(resultQ, &r, 0);
        // Use the photo cooldown, independent of the one-minute warning limit.
        if (s.away && SEND_PHOTO && (lastPhoto == 0 || millis() - lastPhoto >= TRIGGER_PHOTO_GAP) && sendPhoto(&img))
          lastPhoto = millis();
      }
      releasePhoto(fb, jpg);
    }
  }
}

// ---------- setup / loop ----------
void addPeer(const uint8_t *mac) {
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, mac, 6);
  memcpy(peer.lmk, ESPNOW_LMK, 16);
  peer.encrypt = true;
  peer.ifidx = WIFI_IF_STA;
  if (esp_now_add_peer(&peer) != ESP_OK) Serial.println("Peer add failed");
}

void setup() {
  Serial.begin(115200);
  if (NODE1_MAC[0] == 0xAA || NODE2_MAC[0] == 0xAA)
    Serial.println("!!! secrets.h still has placeholder node MACs: node messages will be ignored !!!");
  pinMode(PIN_BUZZER, OUTPUT); digitalWrite(PIN_BUZZER, LOW);
  pinMode(PIN_FLASH, OUTPUT);  digitalWrite(PIN_FLASH, LOW);
  pinMode(PIN_PIR, INPUT_PULLDOWN);
  pinMode(PIN_SOUND, INPUT);
  pinMode(PIN_BUTTON, INPUT_PULLUP);

  rxQ     = xQueueCreate(10, sizeof(Packet));
  shotQ   = xQueueCreate(1, sizeof(Shot));
  resultQ = xQueueCreate(4, sizeof(Result));
  alertQ  = xQueueCreate(12, sizeof(Alert));

  if (!initCamera()) { Serial.println("Camera init failed, restarting"); delay(3000); ESP.restart(); }

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  for (int i = 0; i < 40 && WiFi.status() != WL_CONNECTED; i++) delay(500);
  WiFi.setSleep(false);   // modem sleep would drop ESP-NOW packets
  if (WiFi.status() != WL_CONNECTED) Serial.println("!!! Wi-Fi not connected: check name/password (2.4 GHz) !!!");
  Serial.printf("Hub MAC %s, Wi-Fi channel %d\n", WiFi.macAddress().c_str(), WiFi.channel());

  if (esp_now_init() != ESP_OK) ESP.restart();
  esp_now_set_pmk((const uint8_t *)ESPNOW_PMK);
  addPeer(NODE1_MAC);
  addPeer(NODE2_MAC);
  esp_now_register_recv_cb(onRecv);

  prefs.begin("hub", false);
  away = prefs.getBool("away", true);
  attachInterrupt(digitalPinToInterrupt(PIN_SOUND), onSound, CHANGE);
  xTaskCreatePinnedToCore(cloudTask, "cloud", 12288, NULL, 1, NULL, 0);
  notify(away ? "Hub started: Outside Home" : "Hub started: In Home");
}

void loop() {
  uint32_t now;
  Packet p;
  while (xQueueReceive(rxQ, &p, 0) == pdTRUE) handlePacket(p);
  now = millis();

  if (authOn && now - authStart > ENTRY_WINDOW_MS) authOn = false;
  if (exitOn && now - exitStart > EXIT_DELAY_MS) { exitOn = false; soundFlag = false; }

  // button: silences the buzzer, monitoring continues
  static bool lastBtn = HIGH;
  static uint32_t btnAt = 0;
  bool btn = digitalRead(PIN_BUTTON);
  if (btn != lastBtn && now - btnAt > 50) {
    btnAt = now;
    lastBtn = btn;
    if (btn == LOW && alarmOn) {
      setAlarm(false);
      muted = true;
      notify("Alarm silenced by hub button");
    }
  }

  // local sensors
  static bool lastPir = false;
  bool pir = digitalRead(PIN_PIR);
  bool sound = soundFlag;
  soundFlag = false;
  bool ready = now > PIR_WARMUP_MS && !authOn && !exitOn;
  if (ready && pir && !lastPir) startSession("motion");
  if (ready && sound && !alarmOn && now - buzzerOffAt > 1500) startSession("loud noise");

  // instant photo on any motion or loud noise, in both modes
  static uint32_t triggerPhotoAt = 0;
  bool moved = pir && !lastPir;
  bool loud = sound && !alarmOn && now - buzzerOffAt > 1500;   // ignore our own buzzer
  if (SEND_PHOTO && now > PIR_WARMUP_MS && (moved || loud) &&
      (triggerPhotoAt == 0 || now - triggerPhotoAt >= TRIGGER_PHOTO_GAP)) {
    triggerPhotoAt = now;
    photoWanted = true;
    Serial.println(moved ? "Motion: taking photo" : "Loud noise: taking photo");
  }
  lastPir = pir;

  // photo session
  now = millis();   // a trigger above may have set newer timestamps
  if (sessionOn) {
    if (now - sessionStart >= SESSION_MS) {
      sessionOn = intrusion = muted = false;
      Serial.println("Session end");
    } else if (now - shotAt >= (intrusion ? INTRUSION_SHOT_MS : NORMAL_SHOT_MS)) {
      shotAt = now;
      Shot s = { away };
      xQueueOverwrite(shotQ, &s);
    }
  }

  // AI results
  Result r;
  while (xQueueReceive(resultQ, &r, 0) == pdTRUE) {
    if (!r.away || !away || authOn || !sessionOn) continue;  // stale or disarmed
    if (muted) continue;
    setAlarm(true);
    if (lastPersonAlert == 0 || millis() - lastPersonAlert > PERSON_ALERT_GAP) {
      lastPersonAlert = millis();
      notify(pir ? "WARNING: person detected (camera + motion)" : "WARNING: person detected (camera)");
    }
  }

  if (alarmOn && millis() - alarmStart > ALARM_MS) {
    setAlarm(false);
    notify("Alarm timed out");
  }

  // a node that has reported before but gone quiet
  for (int n = 1; n <= 2; n++) {
    if (lastSeen[n] && !silentReported[n] && millis() - lastSeen[n] > NODE_SILENT_MS) {
      silentReported[n] = true;
      notify(n == NODE_DOOR ? "Door node is not responding" : "Outside node is not responding");
    }
  }
  delay(10);
}
