// SPDX-FileCopyrightText: 2026 Christian Port
// SPDX-License-Identifier: MIT OR GPL-2.0-only
#include <Arduino.h>
#include <WiFi.h>
#include "wifi_setup.h"

void setup() {
  wifiSetup.checkBootCount();   // first thing: counts quick power cycles
  Serial.begin(115200);

  wifiSetup.setLog(&Serial);
  wifiSetup.setApPassword("mysecret");   // setup AP: "<hostname>-Setup", http://192.168.4.1
  wifiSetup.setForcePin(9);               // e.g. BOOT button, held 1 s opens the setup AP
  wifiSetup.addParam("mqtt", "MQTT-Server", "", 49);
  wifiSetup.addParam("mqtt_pw", "MQTT-Passwort", "", 32, WifiSetupParamType::PASSWORD);
  wifiSetup.addParam("interval", "Intervall [s]", "60", 6, WifiSetupParamType::NUMBER);

  // defaults are only used as long as nothing is stored in NVS
  wifiSetup.loadConfig({"", "", "ESP-Example"});
  wifiSetup.start();

  Serial.printf("MQTT server: %s, interval: %ld s\n",
                wifiSetup.param("mqtt").c_str(), wifiSetup.param("interval").toInt());
}

void loop() {
  wifiSetup.loop();
}
