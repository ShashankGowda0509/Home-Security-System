#pragma once
#include "config.h"
#include "telemetry.h"
#if __has_include("adafruit_secrets.h")
#include "adafruit_secrets.h"
#include <mqtt_client.h>
// WiFiClientSecure shadows the IDF header with an Arduino-specific version.
extern "C" esp_err_t esp_crt_bundle_attach(void*);
#include <atomic>

static QueueHandle_t samples;
static std::atomic<bool> online{false}, refreshFeeds{false};

struct Cloud : Snapshot {
    void restore(bool on) { active = on; }
    void sync(int state) {
        if (!samples) return;
        static uint32_t last = 0;
        if (door == state && millis() - last < 100) return;
        door = state;
        last = millis();
        xQueueOverwrite(samples, static_cast<const Snapshot*>(this));
    }
};
static Cloud cloud;

static void mqttEvent(void*, esp_event_base_t, int32_t id, void*) {
    if (id == MQTT_EVENT_CONNECTED) {
        refreshFeeds = true;
        online = true;
        Serial.println("Adafruit IO connected");
    } else if (id == MQTT_EVENT_DISCONNECTED || id == MQTT_EVENT_ERROR) {
        online = false;
        Serial.println("Adafruit IO offline");
    }
}

static void publishLoop(void*) {
    esp_mqtt_client_config_t cfg{};
    cfg.uri = "mqtts://io.adafruit.com:8883";
    cfg.username = aioUser;
    cfg.password = aioKey;
    cfg.crt_bundle_attach = esp_crt_bundle_attach;
    cfg.reconnect_timeout_ms = 30000;
    esp_mqtt_client_handle_t client = nullptr;
    Schedule plan;
    Snapshot s;
    for (;;) {
        delay(200);
        if (!WiFi.isConnected() || WiFi.channel() != channel || time(nullptr) < 1700000000) continue;
        if (!client) {
            client = esp_mqtt_client_init(&cfg);
            if (!client || esp_mqtt_client_register_event(client, MQTT_EVENT_ANY, mqttEvent, nullptr) != ESP_OK ||
                esp_mqtt_client_start(client) != ESP_OK) {
                if (client) esp_mqtt_client_destroy(client);
                client = nullptr;
                Serial.println("Adafruit IO startup failed");
                delay(30000);
            }
            continue;
        }
        if (!online || !xQueuePeek(samples, &s, 0)) continue;
        if (refreshFeeds.exchange(false)) plan.connected();
        if (esp_mqtt_client_get_outbox_size(client)) continue;
        uint32_t now = millis();
        Feed f = plan.next(s, now);
        if (f == FeedCount) continue;
        char topic[128], payload[96];
        snprintf(topic, sizeof(topic), "%s/feeds/%s", aioUser, feedNames[f]);
        plan.payload(payload, sizeof(payload), f, s, now);
        if (esp_mqtt_client_enqueue(client, topic, payload, 0, 1, 0, true) >= 0)
            plan.queued(f, s, now);
    }
}
#else
struct Cloud {
    void restore(bool) {}
    void alarm(bool) {}
    void motion() {}
    void shake() {}
    void sound() {}
    void sync(int) {}
};
static Cloud cloud;
#endif

static void startCloud() {
#if ENABLE_VISION || __has_include("adafruit_secrets.h")
    WiFi.setAutoReconnect(true);
    WiFi.begin(ssid, wifiPassword, channel);
    configTime(0, 0, "pool.ntp.org");
#endif
#if __has_include("adafruit_secrets.h")
    samples = xQueueCreate(1, sizeof(Snapshot));
    if (!samples || xTaskCreate(publishLoop, "telemetry", 6144, nullptr, 1, nullptr) != pdPASS)
        Serial.println("Telemetry unavailable");
#endif
}
