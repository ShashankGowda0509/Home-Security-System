#include "radio.h"

Input reed, vibration;
Request request;
QueueHandle_t pending;
uint32_t lastShake, lastReport;
bool resync;

void report(Event event) {
    if (!xQueueSend(pending, &event, 0)) {
        Serial.println("Door queue overflow");
        resync = true;
    }
}

void setup() {
    Serial.begin(115200);
    startRadio(Door);
    pending = xQueueCreate(16, sizeof(Event));
    if (!pending) haltBoard("Door queue failed");
    reed.begin(33, INPUT_PULLUP);
    vibration.begin(32, INPUT);
    report(reed.stable ? Open : Closed);
}

void loop() {
    if (reed.edge()) report(reed.stable ? Open : Closed);
    if (vibration.edge(5) && vibration.stable && millis() - lastShake > 2000) {
        report(Shake);
        lastShake = millis();
    }
    Result answer;
    if (request.poll(answer, true) && answer != Seen) {
        Serial.println("Hub did not confirm");
        resync = true;
    }
    Event next;
    if (!request.tries) {
        if (xQueueReceive(pending, &next, 0)) request.begin(next);
        else if (millis() - lastReport >= (resync ? 3000u : 60000u)) {
            request.begin(reed.stable ? Open : Closed);
            lastReport = millis();
            resync = false;
        }
    }
    delay(2);
}
