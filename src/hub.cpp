#include "radio.h"
#include "vision.h"
#include "adafruit.h"

Policy policy;
Sequence history[2];
Input exitKey, motion, soundSensor;
constexpr int buzzer = 12;
uint32_t lastDoor;
const char* counters[] = {"outside", "door"};

void updateBuzzer() {
    digitalWrite(buzzer, policy.alarm ? HIGH : LOW);
    cloud.alarm(policy.alarm);
}

#include "panel.h"

void process(const Received& r) {
    const Packet& p = r.msg;
    if (r.from == Outside ? p.event != Code :
        (p.event != Open && p.event != Closed && p.event != Shake)) return;
    Sequence& seq = history[r.from];
    if (seq.fresh(p.id)) {
        if (!nv.putULong64(counters[r.from], p.id)) {
            policy.alarm = true;
            updateBuzzer();
            haltBoard("Storage failure");
        }
        seq.last = p.id;
        seq.result = Seen;
        bool before = policy.alarm;
        if (p.event == Code) {
            seq.result = policy.code(strlen(passcode) == 6 && !strcmp(passcode, p.digits), millis());
            nv.putUChar("failures", policy.failures);
        } else if (p.event == Shake) {
            cloud.shake();
            Serial.println("Vibration");
        } else {
            lastDoor = millis();
            policy.door(p.event == Open, lastDoor);
            Serial.println(policy.open ? "Door open" : "Door closed");
        }
        updateBuzzer();
        if (before != policy.alarm) {
            nv.putBool("alarm", policy.alarm);
            Serial.println(policy.alarm ? "ALARM" : "Alarm reset");
            if (policy.alarm) requestVision();
        }
    }
    Packet response{};
    response.id = p.id;
    response.version = 1;
    response.event = Reply;
    response.result = seq.previous(p.id);
    transmit(r.from, response);
}

void setup() {
    Serial.begin(115200);
    pinMode(buzzer, OUTPUT);
    updateBuzzer();
    startRadio(Hub);
    for (int i = 0; i < 2; ++i) history[i].last = nv.getULong64(counters[i]);
    policy.alarm = nv.getBool("alarm");
    cloud.restore(policy.alarm);
    updateBuzzer();
    policy.failures = nv.getUChar("failures");
    policy.lockedAt = millis();
    exitKey.begin(15, INPUT_PULLUP);
    motion.begin(13, INPUT);
    soundSensor.begin(14, INPUT);
    startPanel();
    startCloud();
    startVision();
}

void loop() {
    uint32_t now = millis();
    uint8_t previous = policy.failures;
    policy.tick(now);
    if (previous != policy.failures) nv.putUChar("failures", policy.failures);
    if (policy.known && now - lastDoor > 90000) {
        Serial.println("Door link stale");
        policy.known = policy.grant = false;
    }
    Received r;
    while (xQueueReceive(inbox, &r, 0)) process(r);
    if (exitKey.edge() && !exitKey.stable) policy.exitButton(millis());
    if (motion.edge() && motion.stable) {
        cloud.motion();
        Serial.println("Motion");
        if (policy.alarm) requestVision();
    }
    if (soundSensor.edge(5) && soundSensor.stable) {
        cloud.sound();
        Serial.println("Sound");
    }
    servicePanel();
    cloud.sync(policy.known ? int(policy.open) : -1);
    delay(2);
}
