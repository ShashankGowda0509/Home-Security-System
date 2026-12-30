#pragma once
#include <WebServer.h>

extern const char panelHtml[] asm("_binary_web_index_html_start");
static WebServer web(80);
struct PanelRequest {
    uint32_t id, at;
    char pin[7];
    bool reset;
};
struct PanelResponse {
    uint32_t id;
    char json[192];
};
static QueueHandle_t commands, responses;

// Only the hub loop reads and changes policy. Slow HTTP clients run separately.
static void servicePanel() {
    PanelRequest req;
    if (!commands || !xQueueReceive(commands, &req, 0)) return;
    uint32_t now = millis();
    if (now - req.at > 500) return;
    const char* result = "";
    if (req.pin[0]) {
        if (req.reset != policy.alarm) result = "changed";
        else {
            Result r = policy.code(strlen(passcode) == 6 && !strcmp(passcode, req.pin), now);
            nv.putUChar("failures", policy.failures);
            if (r == Reset) {
                updateBuzzer();
                nv.putBool("alarm", false);
                Serial.println("Alarm reset");
            }
            result = r == Reset ? "reset" : r == Granted ? "granted" :
                     r == Locked ? "locked" : r == Denied ? "denied" : "close";
        }
    }
    policy.tick(now);
    PanelResponse reply{};
    reply.id = req.id;
    snprintf(reply.json, sizeof(reply.json),
        "{\"alarm\":%d,\"door\":%d,\"grant\":%u,\"lock\":%u,\"result\":\"%s\"}",
        int(policy.alarm), policy.known ? int(policy.open) : -1,
        policy.grant ? unsigned((30999 - (now - policy.grantedAt)) / 1000) : 0u,
        policy.failures >= 3 ? unsigned((60999 - (now - policy.lockedAt)) / 1000) : 0u, result);
    xQueueOverwrite(responses, &reply);
}

static bool localRequest() {
    if (web.client().localIP() != WiFi.softAPIP() || web.hostHeader() != WiFi.softAPIP().toString()) {
        web.send(403);
        return false;
    }
    web.sendHeader("Cache-Control", "no-store");
    web.sendHeader("X-Frame-Options", "DENY");
    return true;
}

static void panelApi() {
    static uint32_t sequence;
    if (!localRequest()) return;
    PanelRequest req{};
    req.id = ++sequence;
    if (web.method() == HTTP_POST) {
        String body = web.arg("plain");
        if (web.header("X-Panel") != "1" || body.length() != 7 ||
            (body[0] != 'R' && body[0] != 'E')) return web.send(400);
        req.reset = body[0] == 'R';
        for (int i = 0; i < 6; i++) {
            char digit = body[i+1];
            if (digit < '0' || digit > '9') return web.send(400);
            req.pin[i] = digit;
        }
    }
    req.at = millis();
    PanelResponse reply;
    if (xQueueSend(commands, &req, 0)) {
        while (xQueueReceive(responses, &reply, pdMS_TO_TICKS(750))) {
            if (reply.id == req.id) return web.send(200, "application/json", reply.json);
        }
    }
    web.send(503);
}

static void startPanel() {
    if (strlen(panelPassword) < 16 || strlen(passcode) != 6 ||
        !WiFi.softAP("HomeEntry-Hub", panelPassword, channel, false, 1)) {
        Serial.println("Panel not configured");
        return;
    }
    commands = xQueueCreate(1, sizeof(PanelRequest));
    responses = xQueueCreate(1, sizeof(PanelResponse));
    if (!commands || !responses) {
        Serial.println("Panel queue unavailable");
        return;
    }
    const char* headers[] = {"X-Panel"};
    web.collectHeaders(headers, 1);
    web.on("/", HTTP_GET, [] {
        if (localRequest()) web.send_P(200, "text/html; charset=utf-8", panelHtml);
    });
    web.on("/state", HTTP_GET, panelApi);
    web.on("/action", HTTP_POST, panelApi);
    if (xTaskCreate([](void*) {
        web.begin();
        for (;;) {
            web.handleClient();
            delay(3);
        }
    }, "panel", 8192, nullptr, 1, nullptr) != pdPASS) Serial.println("Panel unavailable");
}
