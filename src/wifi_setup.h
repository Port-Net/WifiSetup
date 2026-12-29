// SPDX-FileCopyrightText: 2026 Christian Port
// SPDX-License-Identifier: MIT OR GPL-2.0-only
#pragma once
// WiFi setup without hard-coded credentials.
//
// Flow:
//  - boot: try STA with stored credentials (AP off)
//  - connected -> done
//  - not connected after INITIAL_CONNECT_TIMEOUT (or no credentials) -> open AP + captive portal,
//    keep retrying STA in the background
//  - AP has an active client -> pause background STA attempts (one radio, one channel:
//    STA scanning would disturb the AP)
//  - STA connected and AP has no active client -> close AP
//  - STA lost for longer than STA_LOST_TIMEOUT -> open AP again
//
// Forced setup mode (only relevant when credentials are stored):
//  - triggered by holding the force pin for FORCE_PRESS_MS, by BOOT_COUNT power-ons in a row
//    (each within BOOT_WINDOW of the previous one), or by forcePortal()
//  - AP opens; an existing STA connection is kept, but no STA attempts are made
//  - after FORCE_TIMEOUT without /config or /save request the AP closes and STA takes over again
//    ("/" and captive portal checks of phones don't count)
//
// Changing the WiFi from remote (e.g. MQTT), with a trial run:
//  - remoteKey() creates a one-time public key, remoteSet() takes the encrypted new credentials
//  - the device leaves the old WiFi and tries the new one; nothing is stored yet, so a power cut brings back the old one
//  - new WiFi connected and the check from setTrialCheck() (e.g. MQTT connected) true for TRIAL_STABLE -> stored
//  - otherwise back to the old WiFi, trialResult() tells why
//
// Stored in NVS (Preferences namespace "wifisetup"): SSID, password, hostname and any extra
// fields added with addParam().
//
// Captive portal: phones look for one after joining a WiFi and then offer or open the page themselves. For that every
// name resolves to the address of the AP. It must not be a private one: Samsung devices and newer Android versions
// take a private address in the DNS answer as "no internet" instead of a portal.
//
// The page never waits for a WiFi scan: a scan takes seconds and leaves the channel of the AP, so the phone would lose
// the connection. The scan runs in the background, when the AP opens and on request of the user.
//
// The timeouts below can be overridden with build flags, e.g. -DWIFI_SETUP_FORCE_TIMEOUT=300000UL

#include <Arduino.h>
#include <vector>
#include "wifi_transfer.h"

#ifndef WIFI_SETUP_AP_IP
#define WIFI_SETUP_AP_IP                  4,3,2,1    // address of the setup AP, with commas
#endif
#ifndef WIFI_SETUP_INITIAL_CONNECT_TIMEOUT
#define WIFI_SETUP_INITIAL_CONNECT_TIMEOUT  20000UL  // first STA try after boot, AP off
#endif
#ifndef WIFI_SETUP_STA_ATTEMPT_TIMEOUT
#define WIFI_SETUP_STA_ATTEMPT_TIMEOUT      15000UL  // one background STA attempt in portal mode
#endif
#ifndef WIFI_SETUP_STA_RETRY_INTERVAL
#define WIFI_SETUP_STA_RETRY_INTERVAL       30000UL  // pause between background attempts
#endif
#ifndef WIFI_SETUP_STA_LOST_TIMEOUT
#define WIFI_SETUP_STA_LOST_TIMEOUT        120000UL  // connection lost -> open portal
#endif
#ifndef WIFI_SETUP_CLIENT_IDLE_TIMEOUT
#define WIFI_SETUP_CLIENT_IDLE_TIMEOUT     300000UL  // AP client without /config activity counts as gone
#endif
#ifndef WIFI_SETUP_NEW_CLIENT_PAUSE
#define WIFI_SETUP_NEW_CLIENT_PAUSE        120000UL  // new AP client: pause background attempts this long
#endif
#ifndef WIFI_SETUP_FORCE_PRESS_MS
#define WIFI_SETUP_FORCE_PRESS_MS            1000UL  // hold time of the force pin
#endif
#ifndef WIFI_SETUP_FORCE_TIMEOUT
#define WIFI_SETUP_FORCE_TIMEOUT           120000UL  // forced AP: close after this long without /config request
#endif
#ifndef WIFI_SETUP_BOOT_COUNT
#define WIFI_SETUP_BOOT_COUNT                   3    // power-ons in a row to force the setup AP
#endif
#ifndef WIFI_SETUP_BOOT_WINDOW
#define WIFI_SETUP_BOOT_WINDOW              10000UL  // boot counter is cleared after this uptime
#endif

#ifndef WIFI_SETUP_TRIAL_CONNECT_TIMEOUT
#define WIFI_SETUP_TRIAL_CONNECT_TIMEOUT    45000UL  // new WiFi not connected after this time: back to the old one
#endif
#ifndef WIFI_SETUP_TRIAL_TIMEOUT
#define WIFI_SETUP_TRIAL_TIMEOUT           180000UL  // whole trial, including the check
#endif
// How long everything must be fine. Longer than the MQTT client needs to notice a dead connection (2-3 x keep-alive
// of 15 s): a connection from the old WiFi must not count.
#ifndef WIFI_SETUP_TRIAL_STABLE
#define WIFI_SETUP_TRIAL_STABLE             60000UL
#endif
#ifndef WIFI_SETUP_REMOTE_KEY_TIMEOUT
#define WIFI_SETUP_REMOTE_KEY_TIMEOUT      120000UL  // one-time key is valid this long
#endif

struct WifiConfig {
  String ssid;
  String password;
  String hostname;      // max. 31 chars
};

enum class WifiSetupParamType { TEXT, PASSWORD, NUMBER };

class WifiSetupClass {
public:
  // --- configuration, call before loadConfig() ---

  // Add an extra input field to the config page.
  // key: max. 15 chars, used as NVS key and form field name; not "ssid", "pass", "host", "boots".
  // PASSWORD fields are never sent to the browser; leaving them empty keeps the stored value.
  bool addParam(const char* key, const char* label, const char* default_value = "",
                uint8_t max_len = 64, WifiSetupParamType type = WifiSetupParamType::TEXT);
  // WPA2 password of the setup AP, at least 8 chars. Default "wifisetup".
  void setApPassword(const char* password);
  // Pin to force the setup AP (held for WIFI_SETUP_FORCE_PRESS_MS). -1 = off (default).
  void setForcePin(int pin, bool active_low = true);
  void setLog(Print* log) { _log = log; }

  // --- startup ---

  // Count quick power cycles. Call as the very first thing in setup() (before any delay).
  void checkBootCount();
  // Load config from NVS. Values missing in NVS are taken from `defaults` / the param defaults
  // and written to NVS, so they survive a later firmware without compiled-in defaults.
  const WifiConfig& loadConfig(const WifiConfig& defaults);
  // Start WiFi (call after loadConfig).
  void start();

  // --- runtime ---

  // Call from loop().
  void loop();
  // Force a STA reconnect (e.g. when MQTT is stuck). Ignored while the portal is open.
  void reconnect();
  // Open the setup AP for WIFI_SETUP_FORCE_TIMEOUT (extended by /config requests).
  void forcePortal();
  // End setup mode, e.g. from a close button. Closes the AP if STA is connected. Without a
  // connection the AP stays open and the background STA attempts resume.
  void cancelPortal();

  // --- change the WiFi from remote ---

  // Additional condition for a new WiFi, e.g. MQTT connected. Without it a WiFi connection is enough.
  void setTrialCheck(bool (*check)()) { _trial_check = check; }
  // Create a one-time public key (base64) for the sender. nullptr on error (see trialResult()), while a trial/setup is
  // running, and without setApPassword(): the password of the setup AP proves who sends.
  const char* remoteKey();
  // Key currently valid, "" if none.
  const char* currentRemoteKey() const { return _transfer.hasKey() ? _key_text : ""; }
  // Encrypted credentials (see wifi_transfer.h). Returns true if a trial was started. The key is used up.
  bool remoteSet(const char* message);
  // Start a trial without encryption, e.g. from a display. false if not possible right now.
  bool tryWifi(const char* ssid, const char* password);
  bool trialActive() const { return _state == State::TRIAL; }
  // Result of the last change, "" if there was none since boot. Never contains the password.
  const String& trialResult() const { return _trial_result; }

  // Address of the setup page, e.g. to show it on a display (text or QR code).
  static String portalUrl();
  bool portalActive() const { return _state == State::PORTAL; }
  const WifiConfig& config() const { return _cfg; }
  // Value of an extra field; empty string for unknown keys.
  const String& param(const char* key) const;

private:
  enum class State { STARTING, CONNECTED, LOST, PORTAL, TRIAL };

  struct Param {
    String key;
    String label;
    String value;
    String default_value;
    uint8_t max_len;
    WifiSetupParamType type;
  };

  void openPortal();
  void loopTrial(uint32_t now, bool sta_ok);
  void endTrial(const char* error);
  bool storeWifiChange(const String& ssid, const String& password);
  void finishWifiChange();
  void stopAp();
  void closePortal();
  void touch();
  void checkForcePin(uint32_t now);
  void startSta();
  void stopSta();
  void saveConfig();
  void requestScan();
  void startScan();
  void loopScan();
  void appendStatus(String& page);
  void handleRoot();
  void handleConfig();
  void handleSave();
  void handleNotFound();
  void logf(const char* fmt, ...);

  WifiConfig _cfg;
  std::vector<Param> _params;
  String _ap_password = "wifisetup";
  bool _own_ap_password = false;
  int _force_pin = -1;
  bool _force_active_low = true;
  State _state = State::STARTING;
  uint32_t _since = 0;          // start of STARTING / LOST
  bool _attempting = false;     // background STA attempt running (portal mode)
  uint32_t _attempt_start = 0;
  uint32_t _last_attempt = 0;
  uint32_t _last_activity = 0;  // last /config or /save request
  uint32_t _new_client_at = 0;  // last time a new client joined the AP
  uint8_t _last_clients = 0;
  uint32_t _restart_at = 0;     // != 0: restart scheduled (after saving)
  bool _forced = false;
  uint32_t _forced_until = 0;
  bool _force_on_start = false; // set by checkBootCount()
  uint8_t _boot_count = 0;
  bool _boot_count_cleared = false;
  bool _pin_active = false;        // force pin: currently at active level
  bool _pin_fired = false;         // force pin: this press already opened the portal
  uint32_t _pin_active_since = 0;  // force pin: start of active level
  bool _scanning = false;       // background scan running
  bool _scan_wanted = false;    // start it in the next loop, after the answer to the browser
  uint8_t _scan_tries = 0;
  uint32_t _scan_tried_at = 0;
  String _networks;             // result: <option> list for the config page
  bool _routes_set = false;
  Print* _log = nullptr;

  WifiTransfer _transfer;
  char _key_text[WifiTransfer::KEY_TEXT_SIZE] = "";
  uint32_t _key_since = 0;
  bool (*_trial_check)() = nullptr;
  String _trial_ssid, _trial_password, _trial_result;
  bool _trial_begun = false;       // old connection is gone, WiFi.begin() called for the new one
  bool _trial_was_connected = false;
  uint32_t _trial_ok_since = 0;
  bool _trial_ok = false;
};

extern WifiSetupClass wifiSetup;
