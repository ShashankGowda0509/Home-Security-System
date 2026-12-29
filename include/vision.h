#pragma once
#include "config.h"
#if ENABLE_VISION
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <esp_camera.h>
#include <base64.h>
#include <time.h>
#include "vision_secrets.h"

static TaskHandle_t visionTask;

static const char* classify() {
    if (!WiFi.isConnected() || WiFi.channel() != channel || time(nullptr) < 1700000000)
        return "offline or clock unavailable";
    camera_fb_t* frame = esp_camera_fb_get();
    if (!frame) return "camera unavailable";
    String image = base64::encode(frame->buf, frame->len);
    esp_camera_fb_return(frame);
    if (!image.length()) return "encoding failed";
    String body = R"json({"model":"qwen/qwen3.8-27b","messages":[{"role":"user","content":[{"type":"text","text":"Is a person visible? Answer only YES or NO."},{"type":"image_url","image_url":{"url":"data:image/jpeg;base64,)json";
    if (!body.concat(image) || !body.concat(R"json("}}]}]})json")) return "memory unavailable";
    image.clear();
    WiFiClientSecure tls;
    tls.setCACert(rootCA);
    HTTPClient http;
    http.setConnectTimeout(5000);
    http.setTimeout(10000);
    if (!http.begin(tls, "https://api.groq.com/openai/v1/chat/completions"))
        return "connection unavailable";
    http.addHeader("Authorization", String("Bearer ") + apiKey);
    http.addHeader("Content-Type", "application/json");
    if (http.POST(body) != 200) return "request failed";
    JsonDocument doc;
    if (deserializeJson(doc, http.getString())) return "invalid response";
    String answer = doc["choices"][0]["message"]["content"] | "";
    answer.trim();
    if (answer == "YES") return "person visible";
    if (answer == "NO") return "no person visible";
    return "uncertain";
}

static void visionLoop(void*) {
    camera_config_t c{};
    c.pin_pwdn = 32;
    c.pin_reset = -1;
    c.pin_xclk = 0;
    c.pin_sccb_sda = 26;
    c.pin_sccb_scl = 27;
    c.pin_d7 = 35; c.pin_d6 = 34; c.pin_d5 = 39; c.pin_d4 = 36;
    c.pin_d3 = 21; c.pin_d2 = 19; c.pin_d1 = 18; c.pin_d0 = 5;
    c.pin_vsync = 25; c.pin_href = 23; c.pin_pclk = 22;
    c.xclk_freq_hz = 20000000;
    c.ledc_timer = LEDC_TIMER_0;
    c.ledc_channel = LEDC_CHANNEL_0;
    c.pixel_format = PIXFORMAT_JPEG;
    c.frame_size = FRAMESIZE_QVGA;
    c.jpeg_quality = 14;
    c.fb_count = 1;
    if (esp_camera_init(&c) != ESP_OK) {
        Serial.println("Camera failed");
        for (;;) delay(60000);
    }
    WiFi.begin(ssid, wifiPassword, channel);
    configTime(0, 0, "pool.ntp.org");
    bool captured = false;
    uint32_t last = 0;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        if (captured && millis() - last < 30000) continue;
        last = millis();
        captured = true;
        Serial.printf("Vision: %s\n", classify());
    }
}

static void startVision() {
    if (xTaskCreate(visionLoop, "vision", 16384, nullptr, 1, &visionTask) != pdPASS)
        Serial.println("Vision unavailable");
}
static void requestVision() {
    if (visionTask) xTaskNotifyGive(visionTask);
}
#else
static void startVision() {}
static void requestVision() {}
#endif
