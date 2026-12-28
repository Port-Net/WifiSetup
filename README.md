WifiSetup Library

WiFi setup for ESP32 (Arduino) without hard-coded credentials.

- boot: connect as STA with the credentials stored in NVS
- not connected after 20 s (or nothing stored): open setup AP `<hostname>-Setup`
  with captive portal (http://192.168.4.1) and keep retrying STA in the background
- background attempts pause while an AP client uses the config page
  (one radio: STA scans would disturb the AP)
- AP closes as soon as STA is connected and no client is active
- forced setup AP via pin (held 1 s), 3 power-ons within 10 s each, or `forcePortal()`;
  closes after 2 min without request to /config, or at once with `cancelPortal()`
- extra input fields via `addParam()` (text, password, number), stored in NVS

Usage: see examples/basic.

```cpp
wifiSetup.checkBootCount();                         // first thing in setup()
wifiSetup.addParam("mqtt", "MQTT-Server", "", 49);
wifiSetup.loadConfig({"ssid", "pw", "ESP-Name"});   // defaults, used until something is stored
wifiSetup.start();
...
wifiSetup.loop();                                   // in loop()
wifiSetup.param("mqtt");
```

Timeouts can be changed with build flags, see `wifi_setup.h`.
