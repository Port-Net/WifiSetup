// SPDX-FileCopyrightText: 2026 Christian Port
// SPDX-License-Identifier: MIT OR GPL-2.0-only
#include "wifi_setup.h"
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <Preferences.h>
#include <stdarg.h>
#include <esp_system.h>

WifiSetupClass wifiSetup;

// Browsers open spare connections without sending anything. WebServer serves one client at a time and would wait 5 s for
// such a connection. Give it up as soon as another client is waiting.
class PortalServer : public WebServer {
public:
  using WebServer::WebServer;
  void handleClient() override {
    if(_currentStatus == HC_WAIT_READ && (millis() - _statusChange) > 200 && !client().available() && _server.hasClient()) {
      client().stop();
    }
    WebServer::handleClient();
  }
};

static PortalServer server(80);
static DNSServer dns;
static const IPAddress apIP(WIFI_SETUP_AP_IP);
static const char* PREFS_NS = "wifisetup";
static const String EMPTY;

String WifiSetupClass::portalUrl() {
  return String("http://") + apIP.toString();
}

static String htmlEscape(const String& in) {
  String out;
  out.reserve(in.length());
  for(char c : in) {
    switch(c) {
      case '&': out += F("&amp;"); break;
      case '<': out += F("&lt;"); break;
      case '>': out += F("&gt;"); break;
      case '"': out += F("&quot;"); break;
      case '\'': out += F("&#39;"); break;
      default: out += c;
    }
  }
  return out;
}

void WifiSetupClass::logf(const char* fmt, ...) {
  if(!_log) return;
  char buf[128];
  va_list args;
  va_start(args, fmt);
  vsnprintf(buf, sizeof(buf), fmt, args);
  va_end(args);
  _log->print("[wifi] ");
  _log->println(buf);
}

// ---------------------------------------------------------------- configuration

bool WifiSetupClass::addParam(const char* key, const char* label, const char* default_value,
                              uint8_t max_len, WifiSetupParamType type) {
  String k(key);
  if(!k.length() || k.length() > 15 || k == "ssid" || k == "pass" || k == "host" || k == "boots" || k == "next") {
    logf("addParam: invalid key '%s'", key);
    return false;
  }
  for(const Param& p : _params) {
    if(p.key == k) {
      logf("addParam: duplicate key '%s'", key);
      return false;
    }
  }
  _params.push_back({k, String(label), String(default_value), String(default_value), max_len, type});
  return true;
}

const String& WifiSetupClass::param(const char* key) const {
  for(const Param& p : _params) {
    if(p.key == key) {
      return p.value;
    }
  }
  return EMPTY;
}

void WifiSetupClass::setApPassword(const char* password) {
  if(strlen(password) < 8) {
    logf("AP password too short, ignored");
    return;
  }
  _ap_password = password;
  _own_ap_password = true;
}

void WifiSetupClass::setForcePin(int pin, bool active_low) {
  _force_pin = pin;
  _force_active_low = active_low;
}

void WifiSetupClass::checkBootCount() {
  // Only real power-ons count; software resets (OTA, restart after save, ...) clear the counter.
  // Brownout is included: a short power cut may end as brownout reset instead of power-on.
  esp_reset_reason_t reason = esp_reset_reason();
  bool power_on = (reason == ESP_RST_POWERON || reason == ESP_RST_BROWNOUT);
  Preferences prefs;
  prefs.begin(PREFS_NS, false);
  uint8_t count = power_on ? prefs.getUChar("boots", 0) + 1 : 0;
  if(count >= WIFI_SETUP_BOOT_COUNT) {
    _force_on_start = true;
  }
  if(count < 10) {
    logf("%d power-ons in a row", count);
    prefs.putUChar("boots", count);
  } else {
    logf("9+ power-ons in a row (maxed out)");
  }
  prefs.end();
  _boot_count = count;
}

const WifiConfig& WifiSetupClass::loadConfig(const WifiConfig& defaults) {
  finishWifiChange();
  bool missing = false;
  Preferences prefs;
  prefs.begin(PREFS_NS, true);
  if(prefs.isKey("ssid")) {
    _cfg.ssid     = prefs.getString("ssid", "");
    _cfg.password = prefs.getString("pass", "");
    _cfg.hostname = prefs.getString("host", "");
  } else {
    _cfg = defaults;
    missing = _cfg.ssid.length() > 0;
  }
  for(Param& p : _params) {
    if(prefs.isKey(p.key.c_str())) {
      p.value = prefs.getString(p.key.c_str(), "");
    } else {
      p.value = p.default_value;
      missing = missing || p.value.length() > 0;
    }
  }
  prefs.end();
  if(!_cfg.hostname.length()) {
    _cfg.hostname = defaults.hostname.length() ? defaults.hostname : String("ESP-WifiSetup");
  }
  if(missing) {
    saveConfig();   // persist compiled-in defaults, so they survive a firmware without them
  }
  return _cfg;
}

// A new WiFi is stored in one step as "next" (ssid \0 password \0) before "ssid" and "pass" are replaced one by one.
// Without it a power cut in between would leave the new SSID with the old password.
bool WifiSetupClass::storeWifiChange(const String& ssid, const String& password) {
  uint8_t data[32 + 1 + 64 + 1] = {}, check[sizeof(data)];
  size_t size = ssid.length() + password.length() + 2;
  if(size > sizeof(data)) {
    return false;
  }
  memcpy(data, ssid.c_str(), ssid.length());
  memcpy(data + ssid.length() + 1, password.c_str(), password.length());
  Preferences prefs;
  prefs.begin(PREFS_NS, false);
  bool ok = prefs.putBytes("next", data, size) == size && prefs.getBytes("next", check, sizeof(check)) == size &&
            !memcmp(data, check, size);
  prefs.end();
  if(ok) {
    finishWifiChange();
  }
  return ok;
}

// Copy "next" to "ssid" and "pass". Also at every start: "next" is only left if this was interrupted.
void WifiSetupClass::finishWifiChange() {
  Preferences prefs;
  prefs.begin(PREFS_NS, false);
  if(prefs.isKey("next")) {
    char data[32 + 1 + 64 + 1 + 1] = {};
    size_t size = prefs.getBytes("next", data, sizeof(data) - 1);
    size_t ssid_length = strlen(data);
    bool ok = true;
    if(ssid_length && ssid_length + 1 < size) {
      const char* password = data + ssid_length + 1;
      prefs.putString("ssid", data);
      prefs.putString("pass", password);
      ok = prefs.getString("ssid", "") == data && prefs.getString("pass", "?") == password;
    }
    if(ok) {
      prefs.remove("next");
    } else {
      logf("storing the new WiFi failed, trying again at the next start");
    }
  }
  prefs.end();
}

void WifiSetupClass::saveConfig() {
  Preferences prefs;
  prefs.begin(PREFS_NS, false);
  if(prefs.isKey("next")) {   // would replace the config at the next start
    prefs.remove("next");
  }
  if(_cfg.ssid.length()) {   // "ssid" marks the config as stored
    prefs.putString("ssid", _cfg.ssid);
    prefs.putString("pass", _cfg.password);
    prefs.putString("host", _cfg.hostname);
  }
  for(const Param& p : _params) {
    prefs.putString(p.key.c_str(), p.value);
  }
  prefs.end();
}

// ---------------------------------------------------------------- state machine

void WifiSetupClass::start() {
  if(!_routes_set) {
    server.on("/", HTTP_GET, [this]() { handleRoot(); });
    server.on("/config", HTTP_GET, [this]() { handleConfig(); });
    server.on("/save", HTTP_POST, [this]() { handleSave(); });
    server.onNotFound([this]() { handleNotFound(); });
    _routes_set = true;
  }
  if(_force_pin >= 0) {
    pinMode(_force_pin, _force_active_low ? INPUT_PULLUP : INPUT_PULLDOWN);
  }
  WiFi.persistent(false);   // credentials live in our own NVS namespace
  WiFi.setHostname(_cfg.hostname.c_str());
  WiFi.mode(WIFI_STA);
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  if(!_cfg.ssid.length()) {
    logf("no credentials stored");
    openPortal();
    return;
  }
  if(_force_on_start) {
    logf("%d power-ons in a row", _boot_count);
    _force_on_start = false;
    forcePortal();
    return;
  }
  WiFi.setAutoReconnect(true);
  startSta();
  WiFi.setHostname(_cfg.hostname.c_str());
  _state = State::STARTING;
  _since = millis();
  logf("connecting to '%s'", _cfg.ssid.c_str());
}

void WifiSetupClass::startSta() {
  WiFi.begin(_cfg.ssid.c_str(), _cfg.password.c_str());
}

void WifiSetupClass::stopSta() {
  WiFi.disconnect(false, false);   // STA only, AP stays up
}

void WifiSetupClass::reconnect() {
  if(_state == State::PORTAL || _state == State::TRIAL || !_cfg.ssid.length()) {
    return;
  }
  logf("reconnect");
  stopSta();
  delay(1);
  startSta();
}

void WifiSetupClass::touch() {
  _last_activity = millis();
  if(_forced) {
    _forced_until = _last_activity + WIFI_SETUP_FORCE_TIMEOUT;
  }
}

void WifiSetupClass::forcePortal() {
  if(_state == State::TRIAL) {
    endTrial("abgebrochen");
  }
  if(!_cfg.ssid.length()) {   // no credentials: the normal portal is open anyway
    if(_state != State::PORTAL) {
      openPortal();
    }
    return;
  }
  logf("setup AP forced for %lu s", WIFI_SETUP_FORCE_TIMEOUT / 1000);
  _forced = true;
  _forced_until = millis() + WIFI_SETUP_FORCE_TIMEOUT;
  if(_state != State::PORTAL) {
    openPortal();
  } else if(_attempting) {
    stopSta();
    _attempting = false;
  }
}

void WifiSetupClass::cancelPortal() {
  if(_state != State::PORTAL || _restart_at) {
    return;
  }
  logf("setup canceled");
  _forced = false;
  if(WiFi.status() == WL_CONNECTED) {
    closePortal();
  } else if(!_attempting) {
    _last_attempt = millis() - WIFI_SETUP_STA_RETRY_INTERVAL;   // next attempt without waiting
  }
}

void WifiSetupClass::checkForcePin(uint32_t now) {
  if(_force_pin < 0) {
    return;
  }
  bool active = (digitalRead(_force_pin) == (_force_active_low ? LOW : HIGH));
  if(active) {
    if(!_pin_active) {
      _pin_active = true;
      _pin_fired = false;
      _pin_active_since = now;
    } else if(!_pin_fired && (now - _pin_active_since) >= WIFI_SETUP_FORCE_PRESS_MS) {
      _pin_fired = true;   // fire once per press
      logf("force pin");
      forcePortal();
    }
  } else {
    _pin_active = false;
  }
}

void WifiSetupClass::openPortal() {
  String ap_ssid = _cfg.hostname + "-Setup";
  logf("opening AP '%s'", ap_ssid.c_str());
  WiFi.setAutoReconnect(false);   // background attempts are done manually
  if(WiFi.status() != WL_CONNECTED) {
    stopSta();   // stop a running connect attempt; an existing connection is kept (forced mode)
  }
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAPConfig(apIP, apIP, IPAddress(255, 255, 255, 0));
  WiFi.softAP(ap_ssid.c_str(), _ap_password.c_str());
#if defined(ESP_IDF_VERSION) && ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 4, 2)
  if(!WiFi.AP.enableDhcpCaptivePortal()) {   // DHCP option 114; only a hint, the redirect works without it
    logf("DHCP option 114 not set");
  }
#endif
  dns.setErrorReplyCode(DNSReplyCode::NoError);
  dns.start(53, "*", apIP);
  server.begin();
  _state = State::PORTAL;
  _attempting = false;
  _last_attempt = millis();
  _last_activity = millis() - WIFI_SETUP_CLIENT_IDLE_TIMEOUT;     // no activity yet
  _new_client_at = millis() - WIFI_SETUP_NEW_CLIENT_PAUSE;
  _last_clients = 0;
  requestScan();   // now, before a phone has joined
}

void WifiSetupClass::requestScan() {
  _scan_wanted = true;
  _scan_tries = 0;
}

void WifiSetupClass::startScan() {
  if(_attempting) {   // a scan cannot run during a connect attempt
    stopSta();
    _attempting = false;
    _last_attempt = millis();
  }
  _scanning = WiFi.scanNetworks(true) != WIFI_SCAN_FAILED;
  _scan_tried_at = millis();
  _scan_wanted = !_scanning && ++_scan_tries < 5;   // fails while a connect attempt is still ending
}

void WifiSetupClass::loopScan() {
  if(_scan_wanted && (!_scan_tries || (millis() - _scan_tried_at) >= 500)) {
    startScan();
  }
  int n = _scanning ? WiFi.scanComplete() : WIFI_SCAN_RUNNING;
  if(n == WIFI_SCAN_RUNNING) {
    return;
  }
  _scanning = false;
  if(n >= 0) {   // failed: keep the last list
    _networks = "";
    for(int i = 0; i < n; i++) {
      _networks += F("<option value='");
      _networks += htmlEscape(WiFi.SSID(i));
      _networks += F("'>");
      _networks += WiFi.RSSI(i);
      _networks += F(" dBm</option>");
    }
  }
  WiFi.scanDelete();
}

void WifiSetupClass::stopAp() {
  _scanning = _scan_wanted = false;
  _networks = "";
  server.stop();
  dns.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  _attempting = false;
  _forced = false;
}

void WifiSetupClass::closePortal() {
  logf("closing AP, STA connected (%s)", WiFi.localIP().toString().c_str());
  stopAp();
  _state = State::CONNECTED;
}

void WifiSetupClass::loop() {
  uint32_t now = millis();

  if(_restart_at && (int32_t)(now - _restart_at) >= 0) {
    ESP.restart();
  }

  if(!_boot_count_cleared && now > WIFI_SETUP_BOOT_WINDOW) {
    _boot_count_cleared = true;
    if(_boot_count) {
      Preferences prefs;
      prefs.begin(PREFS_NS, false);
      prefs.putUChar("boots", 0);
      prefs.end();
    }
  }

  checkForcePin(now);
  if(_transfer.hasKey() && (now - _key_since) >= WIFI_SETUP_REMOTE_KEY_TIMEOUT) {
    logf("remote key expired");
    _transfer.clear();
  }

  bool sta_ok = (WiFi.status() == WL_CONNECTED);

  switch(_state) {
    case State::STARTING:
      if(sta_ok) {
        logf("connected");
        _state = State::CONNECTED;
      } else if(now - _since > WIFI_SETUP_INITIAL_CONNECT_TIMEOUT) {
        openPortal();
      }
      break;

    case State::CONNECTED:
      if(!sta_ok) {
        logf("connection lost");
        _state = State::LOST;
        _since = now;
      }
      break;

    case State::LOST:
      if(sta_ok) {
        logf("reconnected");
        _state = State::CONNECTED;
      } else if(now - _since > WIFI_SETUP_STA_LOST_TIMEOUT) {
        openPortal();
      }
      break;

    case State::TRIAL:
      loopTrial(now, sta_ok);
      break;

    case State::PORTAL: {
      dns.processNextRequest();
      server.handleClient();
      loopScan();
      now = millis();   // a request takes time and sets _last_activity, which must not be later than now

      uint8_t clients = WiFi.softAPgetStationNum();
      if(clients > _last_clients) {
        _new_client_at = now;   // new client: pause background attempts for a while, so it can reach /config
      }
      _last_clients = clients;

      if(_forced) {
        // no background attempts; just wait for the timeout
        if(!_restart_at && (int32_t)(now - _forced_until) >= 0) {
          logf("forced setup timeout");
          if(sta_ok) {
            closePortal();
          } else {
            logf("closing AP, connecting to '%s'", _cfg.ssid.c_str());
            stopAp();
            startSta();
            _state = State::STARTING;
            _since = now;
          }
        }
        break;
      }
      bool client_active = clients && ((now - _last_activity) < WIFI_SETUP_CLIENT_IDLE_TIMEOUT ||
                                       (now - _new_client_at) < WIFI_SETUP_NEW_CLIENT_PAUSE);

      if(sta_ok) {
        _attempting = false;
        if(!client_active && !_restart_at) {
          closePortal();
        }
      } else if(_attempting) {
        if(client_active || (now - _attempt_start) > WIFI_SETUP_STA_ATTEMPT_TIMEOUT) {
          stopSta();
          _attempting = false;
          _last_attempt = now;
        }
      } else if(!client_active && !_scanning && !_scan_wanted && _cfg.ssid.length() &&
                (now - _last_attempt) > WIFI_SETUP_STA_RETRY_INTERVAL) {
        logf("background attempt '%s'", _cfg.ssid.c_str());
        _attempting = true;
        _attempt_start = now;
        startSta();
      }
      break;
    }
  }
}

// ---------------------------------------------------------------- change the WiFi from remote

const char* WifiSetupClass::remoteKey() {
  if(!_own_ap_password) {   // the default is public, it does not prove who sends
    _trial_result = F("Fehler: erst ein eigenes Passwort für das Einrichtungs-WLAN setzen");
    return nullptr;
  }
  if(_state != State::CONNECTED || _restart_at || !_transfer.newKey(_key_text)) {
    _trial_result = F("Fehler: gerade nicht möglich");
    return nullptr;
  }
  _key_since = millis();
  logf("remote key created");
  return _key_text;
}

bool WifiSetupClass::remoteSet(const char* message) {
  char ssid[33], password[65];
  switch(_transfer.open(message, _ap_password.c_str(), ssid, password)) {
    case WifiTransfer::Result::NO_KEY:
      logf("remote: no valid key, ignored");
      return false;
    case WifiTransfer::Result::INVALID:
      logf("remote: message rejected");
      _trial_result = F("Fehler: Nachricht abgelehnt (Passwort des Einrichtungs-WLANs falsch?)");
      return false;
    case WifiTransfer::Result::OK:
      break;
  }
  bool started = tryWifi(ssid, password);
  memset(password, 0, sizeof(password));
  return started;
}

bool WifiSetupClass::tryWifi(const char* ssid, const char* password) {
  if(_state != State::CONNECTED || _restart_at || !ssid[0]) {
    _trial_result = F("Fehler: gerade nicht möglich");
    return false;
  }
  _trial_ssid = ssid;
  _trial_password = password;
  _trial_result = "";
  _trial_begun = _trial_was_connected = _trial_ok = false;
  logf("trying '%s'", ssid);
  WiFi.setAutoReconnect(false);   // would reconnect to the old one
  stopSta();
  _state = State::TRIAL;
  _since = millis();
  return true;
}

void WifiSetupClass::loopTrial(uint32_t now, bool sta_ok) {
  uint32_t elapsed = now - _since;
  if(!_trial_begun) {
    if(!sta_ok) {
      // rejected while the old connection is still closing: again in the next loop
      _trial_begun = WiFi.begin(_trial_ssid.c_str(), _trial_password.c_str()) != WL_CONNECT_FAILED;
      WiFi.setAutoReconnect(_trial_begun);
      if(!_trial_begun && elapsed > WIFI_SETUP_TRIAL_CONNECT_TIMEOUT) {
        endTrial("WLAN startet nicht");
      }
    } else if(elapsed > WIFI_SETUP_TRIAL_CONNECT_TIMEOUT) {
      endTrial("altes WLAN lässt sich nicht trennen");
    }
    return;
  }
  _trial_was_connected = _trial_was_connected || sta_ok;
  bool ok = sta_ok && (!_trial_check || _trial_check());
  if(ok && !_trial_ok) {
    _trial_ok_since = now;
  }
  _trial_ok = ok;
  if(ok && (now - _trial_ok_since) >= WIFI_SETUP_TRIAL_STABLE) {
    endTrial(nullptr);
  } else if(!_trial_was_connected && elapsed > WIFI_SETUP_TRIAL_CONNECT_TIMEOUT) {
    endTrial("keine Verbindung (Name oder Passwort falsch?)");
  } else if(!ok && elapsed > WIFI_SETUP_TRIAL_TIMEOUT) {   // ok: let it finish the stable time
    endTrial(sta_ok ? "WLAN verbunden, aber MQTT nicht erreichbar" : "Verbindung instabil");
  }
}

// error == nullptr: keep and store the new WiFi, otherwise back to the old one
void WifiSetupClass::endTrial(const char* error) {
  if(!error && !storeWifiChange(_trial_ssid, _trial_password)) {
    error = "Speichern fehlgeschlagen";
  }
  if(!error) {
    _cfg.ssid = _trial_ssid;
    _cfg.password = _trial_password;
    _trial_result = String(F("ok: ")) + _trial_ssid;
    _state = State::CONNECTED;
  } else {
    _trial_result = String(F("Fehler: '")) + _trial_ssid + F("': ") + error;
    WiFi.setAutoReconnect(false);   // the core must not reconnect between the next two calls
    stopSta();
    startSta();
    WiFi.setAutoReconnect(true);
    _state = State::STARTING;   // opens the portal if the old WiFi is gone too
    _since = millis();
  }
  _trial_password = "";
  logf("trial: %s", _trial_result.c_str());
}

// ---------------------------------------------------------------- web portal

static const char PAGE_HEAD[] PROGMEM = R"(<!DOCTYPE html><html><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>WiFi Setup</title><style>
body{font-family:sans-serif;max-width:420px;margin:1em auto;padding:0 1em;color:#222}
label{display:block;margin-top:.8em;font-size:.9em}
input{width:100%;box-sizing:border-box;padding:.5em;font-size:1em}
button{margin-top:1.2em;width:100%;padding:.7em;font-size:1em}
.b{display:block;margin-top:1.2em;padding:.7em;background:#ddd;color:#222;text-align:center;text-decoration:none}
.st{background:#eee;padding:.5em;font-size:.85em}
</style></head><body>)";

void WifiSetupClass::appendStatus(String& page) {
  page += F("<h2>");
  page += htmlEscape(_cfg.hostname);
  page += F("</h2><div class='st'>WLAN: ");
  if(WiFi.status() == WL_CONNECTED) {
    page += F("verbunden, IP ");
    page += WiFi.localIP().toString();
  } else if(_cfg.ssid.length()) {
    page += F("nicht verbunden mit '");
    page += htmlEscape(_cfg.ssid);
    page += '\'';
  } else {
    page += F("nicht konfiguriert");
  }
  if(_forced) {
    page += F("<br>Setup-Modus aktiv, schließt ");
    page += WIFI_SETUP_FORCE_TIMEOUT / 60000;
    page += F(" min nach dem letzten Aufruf der Konfiguration");
  }
  page += F("</div>");
}

// Status page. Captive portal checks of phones end up here (via handleNotFound),
// so this page does NOT count as activity.
void WifiSetupClass::handleRoot() {
  String page = FPSTR(PAGE_HEAD);
  appendStatus(page);
  page += F("<a class='b' href='/config'>Konfiguration</a></body></html>");
  server.send(200, "text/html", page);
}

// Config form. Counts as activity: pauses background STA attempts and extends the forced setup timer.
void WifiSetupClass::handleConfig() {
  touch();
  if(server.hasArg("scan")) {
    requestScan();
    String wait = FPSTR(PAGE_HEAD);
    wait += F("<meta http-equiv='refresh' content='6;url=/config'><p>Suche WLANs ...</p>"
              "<a class='b' href='/config'>Weiter</a></body></html>");
    server.send(200, "text/html", wait);
    return;
  }

  String page;
  page.reserve(3000 + _networks.length() + _params.size() * 150);
  page += FPSTR(PAGE_HEAD);
  appendStatus(page);
  page += F("<form method='post' action='/save'>"
            "<label>SSID</label><input name='ssid' list='nets' maxlength='32' value='");
  page += htmlEscape(_cfg.ssid);
  page += F("'><datalist id='nets'>");
  page += _networks;
  page += F("</datalist><a href='/config?scan=1'>WLANs neu suchen</a>"
            "<label>Passwort (leer = unverändert)</label><input name='pass' type='password' maxlength='64'>"
            "<label>Hostname</label><input name='host' maxlength='31' value='");
  page += htmlEscape(_cfg.hostname);
  page += '\'';
  page += '>';
  for(const Param& p : _params) {
    bool is_pw = (p.type == WifiSetupParamType::PASSWORD);
    page += F("<label>");
    page += htmlEscape(p.label);
    if(is_pw) {
      page += F(" (leer = unverändert)");
    }
    page += F("</label><input name='p_");
    page += p.key;
    page += F("' type='");
    page += is_pw ? F("password") : (p.type == WifiSetupParamType::NUMBER ? F("number") : F("text"));
    page += F("' maxlength='");
    page += p.max_len;
    page += '\'';
    if(!is_pw) {
      page += F(" value='");
      page += htmlEscape(p.value);
      page += '\'';
    }
    page += '>';
  }
  page += F("<button type='submit'>Speichern &amp; Neustart</button></form></body></html>");
  server.send(200, "text/html", page);
}

void WifiSetupClass::handleSave() {
  touch();
  String ssid = server.arg("ssid");
  String pass = server.arg("pass");
  String host = server.arg("host");
  ssid.trim();
  host.trim();
  if(!ssid.length()) {
    server.send(400, "text/plain", "SSID fehlt");
    return;
  }
  if(ssid != _cfg.ssid || pass.length()) {
    _cfg.password = pass;   // new SSID without password = open network
  }
  _cfg.ssid = ssid.substring(0, 32);
  if(host.length()) {
    _cfg.hostname = host.substring(0, 31);
  }
  for(Param& p : _params) {
    String name = "p_" + p.key;
    if(!server.hasArg(name)) {
      continue;
    }
    String val = server.arg(name);
    if(p.type == WifiSetupParamType::PASSWORD) {
      if(!val.length()) {
        continue;   // empty = keep
      }
    } else {
      val.trim();
    }
    p.value = val.substring(0, p.max_len);
  }
  saveConfig();
  logf("config saved, restarting");

  String page = FPSTR(PAGE_HEAD);
  page += F("<h2>Gespeichert</h2><p>Das Gerät startet neu und verbindet sich mit '");
  page += htmlEscape(_cfg.ssid);
  page += F("'. Klappt das nicht, öffnet sich der Setup-AP nach ca. 20&nbsp;s wieder.</p></body></html>");
  server.send(200, "text/html", page);
  _restart_at = millis() + 1500;
}

void WifiSetupClass::handleNotFound() {
  // no touch(): OS connectivity checks must not keep the AP alive
  // captive portal: send every unknown request (OS connectivity checks etc.) to the setup page
  server.sendHeader("Location", portalUrl() + "/", true);
  server.send(302, "text/plain", "");
}
