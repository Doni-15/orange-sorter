#include <Arduino.h>

void setup() {
    Serial.begin(115200);
    Serial.println("OrangeSorter Initialized");
}

void loop() {
    Serial.println("System Running...");
    delay(1000);
}