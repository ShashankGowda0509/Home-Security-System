#include "radio.h"
#include <BluetoothSerial.h>
#include <LiquidCrystal_I2C.h>

BluetoothSerial phone;
LiquidCrystal_I2C lcd(0x27, 16, 2);
Request request;
Input button;
char line[13];
size_t used;
bool invalid;
uint32_t activity;

void display(const char* text) {
    lcd.clear();
    lcd.print(text);
    if (phone.hasClient()) phone.println(text);
    activity = millis();
}

void setup() {
    Serial.begin(115200);
    startRadio(Outside);
    button.begin(33, INPUT_PULLUP);
    lcd.init();
    lcd.backlight();
    if (!phone.begin("HomeEntry")) haltBoard("Bluetooth failed");
    display("Enter code");
}

void loop() {
    Result answer;
    if (request.poll(answer)) {
        switch (answer) {
            case Granted: display("Entry granted"); break;
            case Locked: display("Locked"); break;
            case Denied: display("Wrong code"); break;
            case Reset: display("Alarm reset"); break;
            case CloseFirst: display("Check door/link"); break;
            default: display("No confirmation");
        }
    }
    if (button.edge() && !button.stable && !request.tries) display("Enter code");
    if (!phone.hasClient() || millis() - activity >= 10000) {
        used = 0;
        invalid = false;
        memset(line, 0, sizeof(line));
        if (millis() - activity >= 10000) display("Enter code");
    }
    if (!request.tries && phone.available()) {
        int c = phone.read();
        activity = millis();
        if (c == '\r' || c == '\n') {
            if (used || invalid) {
                request.begin(Code, invalid || used != 6 ? "" : line);
                memset(line, 0, sizeof(line));
                used = 0;
                invalid = false;
                display("Checking...");
            }
        } else if (c >= '0' && c <= '9' && used < 6) {
            line[used++] = char(c);
        } else invalid = true;
    }
    delay(2);
}
