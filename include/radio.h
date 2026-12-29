#pragma once
#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <Preferences.h>
#include "config.h"
#include "policy.h"

enum Node : uint8_t { Outside, Door, Hub };
struct Packet {
    uint64_t id;
    Event event;
    Result result;
    char digits[13];
    uint8_t version;
};
struct Received { Node from; Packet msg; };
static QueueHandle_t inbox;
static Preferences nv;
static Node selfNode;

static void haltBoard(const char* reason) {
    Serial.println(reason);
    for (;;) delay(1000);
}

static void receivePacket(const uint8_t* addr, const uint8_t* bytes, int length) {
    if (length != sizeof(Packet)) return;
    Received r{};
    memcpy(&r.msg, bytes, length);
    if (r.msg.version != 1 || !r.msg.id || r.msg.digits[12]) return;
    for (int i = 0; i < 3; ++i) {
        if ((selfNode == Hub) == (i == Hub)) continue;
        if (memcmp(addr, peers[i], 6) == 0) {
            r.from = Node(i);
            xQueueSend(inbox, &r, 0);
            return;
        }
    }
}

static void startRadio(Node role) {
    selfNode = role;
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(false);
    WiFi.disconnect();
    Serial.print("Station MAC ");
    Serial.println(WiFi.macAddress());
    uint8_t mac[6];
    WiFi.macAddress(mac);
    if (memcmp(mac, peers[role], 6)) haltBoard("Run configure.py with the three station MACs.");
    inbox = xQueueCreate(16, sizeof(Received));
    if (!inbox || !nv.begin("intruder") ||
        esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE) != ESP_OK ||
        esp_now_init() != ESP_OK || esp_now_set_pmk(keys[2]) != ESP_OK)
        haltBoard("Radio/storage startup failed");
    for (int i = 0; i < 3; ++i) {
        if ((role == Hub) == (i == Hub)) continue;
        esp_now_peer_info_t peer{};
        memcpy(peer.peer_addr, peers[i], 6);
        memcpy(peer.lmk, keys[role == Hub ? i : int(role)], 16);
        peer.encrypt = true;
        peer.channel = channel;
        if (esp_now_add_peer(&peer) != ESP_OK) haltBoard("Peer failed");
    }
    if (esp_now_register_recv_cb(receivePacket) != ESP_OK) haltBoard("Receiver failed");
}

static void transmit(Node dest, const Packet& p) {
    esp_now_send(peers[dest], reinterpret_cast<const uint8_t*>(&p), sizeof(p));
}

struct Request {
    Packet packet{};
    uint32_t sent = 0;
    int tries = 0;
    void begin(Event kind, const char* input = "") {
        packet = {};
        packet.id = nv.getULong64("seq") + 1;
        if (!packet.id || !nv.putULong64("seq", packet.id)) haltBoard("Counter failure");
        packet.version = 1;
        packet.event = kind;
        strlcpy(packet.digits, input, sizeof(packet.digits));
        tries = 1;
        sent = millis();
        transmit(Hub, packet);
    }
    // Returns true on completion, including timeout.
    bool poll(Result& answer, bool reliable = false) {
        Received r;
        while (xQueueReceive(inbox, &r, 0)) {
            if (tries && r.msg.event == Reply && r.msg.id == packet.id) {
                answer = r.msg.result;
                packet = {};
                tries = 0;
                return true;
            }
        }
        if (!tries || millis() - sent < (tries >= 5 && reliable ? 3000u : 250u)) return false;
        if (tries >= 5 && reliable) {
            Serial.println("Retrying unconfirmed event");
            sent = millis();
            transmit(Hub, packet);
            return false;
        }
        if (tries >= 5) {
            tries = 0;
            packet = {};
            answer = Stale;
            return true;
        }
        ++tries;
        sent = millis();
        transmit(Hub, packet);
        return false;
    }
};

struct Input {
    uint8_t pin;
    bool raw, stable;
    uint32_t changed;
    void begin(uint8_t gpio, uint8_t mode) {
        pin = gpio;
        pinMode(pin, mode);
        raw = stable = digitalRead(pin);
        changed = millis();
    }
    bool edge(uint32_t ms = 40) {
        bool sample = digitalRead(pin);
        if (raw != sample) {
            raw = sample;
            changed = millis();
        }
        if (raw == stable || millis() - changed < ms) return false;
        stable = raw;
        return true;
    }
};
