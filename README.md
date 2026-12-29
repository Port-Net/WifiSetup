WifiSetup Library

WiFi setup for ESP32 (Arduino) without hard-coded credentials.

- boot: connect as STA with the credentials stored in NVS
- not connected after 20 s (or nothing stored): open setup AP `<hostname>-Setup`
  with captive portal (http://4.3.2.1) and keep retrying STA in the background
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

## Captive portal

Phones check after joining a WiFi whether they have to sign in somewhere, and then offer or open the setup page
themselves. The library answers every name with the address of the AP and redirects every unknown page to the setup page.

- The address is 4.3.2.1 since 0.4.0 (before: 192.168.4.1). Samsung devices are reported to ignore a portal whose DNS
  answer is a private address, and newer Android versions can treat it as "no internet".
  Other address: `-DWIFI_SETUP_AP_IP=192,168,4,1`.
- With ESP-IDF 5.4.2 or newer the address is also announced with DHCP option 114. Android only accepts https there and
  ignores it.
- The list of WiFis is scanned in the background when the AP opens, so the config page appears at once. A scan leaves the
  channel of the AP, phones may lose the connection meanwhile; "WLANs neu suchen" on the page repeats it.
- `WifiSetupClass::portalUrl()` returns the address, e.g. to show it as text or QR code on a display.

## Changing the WiFi from remote

For devices without display or button. The library does not know MQTT; the application passes two texts around, e.g. over
its existing MQTT connection:

```cpp
wifiSetup.setTrialCheck([]() { return mqtt.connected(); });  // what must work in the new WiFi before it is stored
const char* key = wifiSetup.remoteKey();                     // on request: one-time public key, valid for 2 min -> publish
wifiSetup.remoteSet(message);                                // encrypted answer: starts the trial
wifiSetup.trialResult();                                     // "ok: <ssid>" or "Fehler: ..."
```

Call all of them from the task that runs `loop()`.

- The device leaves the old WiFi and tries the new one. Only if WiFi and the check are fine for 60 s it is stored.
- Otherwise it returns to the old WiFi: after 45 s without connection, after 3 min without MQTT. A restart or power cut
  during the trial also brings back the old WiFi.
- Encryption: X25519 with a one-time key, HKDF-SHA256 and AES-256-GCM from mbedTLS, format in `wifi_transfer.h`.
  The password of the setup AP is part of the key, so only somebody who knows it can move the device. Without
  own password (`setApPassword()`) the device refuses. Use a long one: somebody who can replace messages on the
  broker could guess a short one offline.

`tools/wifi_umzug.py` moves devices that use the topics `<device>/system/wifikey` and `<device>/system/wifi`
(needs `cryptography` and `paho-mqtt`). Tests on a PC: `test/run.sh`.

Timeouts can be changed with build flags, see `wifi_setup.h`.

## License

Copyright (c) 2026 Christian Port

Dual licensed, use it under either of these licenses, at your choice:

- MIT, see `LICENSE-MIT`
- GPL-2.0, see `LICENSE-GPL-2.0`

SPDX: `MIT OR GPL-2.0-only`
