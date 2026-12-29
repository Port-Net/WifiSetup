// SPDX-FileCopyrightText: 2026 Christian Port
// SPDX-License-Identifier: MIT OR GPL-2.0-only
// Trial run of a new WiFi with simulated WiFi and MQTT, and the captive portal. Call: see test/run.sh
#include "stubs/WiFi.h"
#include "stubs/Preferences.h"
#include "stubs/DNSServer.h"
#include "stubs/WebServer.h"
#include "../src/wifi_setup.h"
uint32_t now_ms; ESPClass ESP; WiFiSim WiFi; std::map<std::string, String> nvs; int writes_left = 1000000;
static bool mqtt_ok;
static int errors = 0;
static void check(bool ok, const char* text) { printf("%s %s\n", ok ? "ok    " : "FEHLER", text); errors += !ok; }
static void run(WifiSetupClass& w, uint32_t ms) { for(uint32_t end = now_ms + ms; now_ms < end; now_ms += 10) w.loop(); }
static uint32_t finish(WifiSetupClass& w) { uint32_t t = now_ms; while(w.trialActive() && now_ms - t < 1000000) { w.loop(); now_ms += 10; } return now_ms - t; }
// fresh device, connected to "alt"
static void boot(WifiSetupClass& w, uint32_t start = 1000) {
  now_ms = start; WiFi = WiFiSim(); nvs.clear(); mqtt_ok = true;
  WiFi.networks = {{"alt", "altaltalt"}, {"neu", "neuneuneu"}};
  w.loadConfig({"alt", "altaltalt", "ESP"});
  w.setTrialCheck([]() { return mqtt_ok; });
  w.setApPassword("espconfig-test");
  w.start();
  run(w, 5000);
}
static bool on_old(WifiSetupClass& w) { run(w, 10000); return WiFi.linked && WiFi.ssid == "alt" && nvs["ssid"] == "alt" && nvs["pass"] == "altaltalt" && w.config().ssid == "alt" && !w.portalActive(); }
int main() {
  uint32_t t;
  { WifiSetupClass w; boot(w);
    check(w.tryWifi("neu", "neuneuneu"), "Probelauf startet");
    check(!w.tryWifi("neu", "neuneuneu") && !w.remoteKey(), "kein zweiter waehrenddessen");
    run(w, 30000); check(nvs["ssid"] == "alt", "waehrend der Probe bleibt das alte WLAN gespeichert");
    t = finish(w) + 30000; check(nvs["ssid"] == "neu" && nvs["pass"] == "neuneuneu" && w.config().ssid == "neu" && WiFi.linked && WiFi.ssid == "neu", "neues WLAN gespeichert");
    check(t > 60000 && t < 70000 && w.trialResult() == "ok: neu", "nach gut 60 s"); }
  { WifiSetupClass w; boot(w); w.tryWifi("neu", "falschfalsch"); t = finish(w);
    check(t < 46000 && on_old(w), "falsches Passwort: nach 45 s zurueck"); check(w.trialResult().find("Passwort") != std::string::npos, "Grund genannt"); }
  { WifiSetupClass w; boot(w); w.tryWifi("weg", "12345678"); finish(w); check(on_old(w) && w.trialResult().find("keine Verbindung") != std::string::npos, "WLAN nicht gefunden: zurueck"); }
  { WifiSetupClass w; boot(w); w.tryWifi("neu", "neuneuneu"); mqtt_ok = false; t = finish(w);
    check(t > 179000 && t < 182000 && on_old(w) && w.trialResult().find("MQTT") != std::string::npos, "kein MQTT: nach 3 min zurueck"); }
  { WifiSetupClass w; boot(w); w.tryWifi("neu", "neuneuneu"); run(w, 45000); mqtt_ok = false; finish(w);
    check(on_old(w), "alte MQTT-Verbindung wird erst nach 45 s als tot erkannt: trotzdem zurueck"); }
  { WifiSetupClass w; boot(w); w.tryWifi("neu", "neuneuneu"); mqtt_ok = false; run(w, 100000); mqtt_ok = true; finish(w);
    check(nvs["ssid"] == "neu", "MQTT kommt spaet: bleibt"); }
  { WifiSetupClass w; boot(w); w.tryWifi("alt", "anderespw"); finish(w); check(on_old(w), "gleiche SSID, falsches Passwort: zurueck"); }
  { WifiSetupClass w; boot(w); w.tryWifi("neu", "neuneuneu"); run(w, 20000); w.reconnect(); check(WiFi.ssid == "neu", "reconnect() stoert die Probe nicht");
    w.forcePortal(); check(!w.trialActive() && w.portalActive() && nvs["ssid"] == "alt", "Einrichtung erzwungen: Probe abgebrochen"); 
    run(w, 200000); check(on_old(w), "danach wieder im alten WLAN"); }
  { WifiSetupClass w; boot(w); w.tryWifi("neu", "falschfalsch"); WiFi.networks.erase("alt"); finish(w); run(w, 30000);
    check(w.portalActive() && WiFi.ap, "auch das alte WLAN weg: Einrichtungs-AP"); }
  { WifiSetupClass w; boot(w, 0xFFFFFFFF - 20000); w.tryWifi("neu", "neuneuneu"); run(w, 100); while(w.trialActive() && now_ms != 200000) { w.loop(); now_ms += 10; }
    check(nvs["ssid"] == "neu", "millis() laeuft waehrenddessen ueber"); }
  { WifiSetupClass w; boot(w); check(w.remoteKey() && strlen(w.currentRemoteKey()) == 44, "Schluessel erzeugt"); run(w, 121000);
    check(!w.currentRemoteKey()[0] && !w.remoteSet("x") && w.trialResult() == "", "Schluessel laeuft nach 2 min ab, danach wird alles ignoriert");
    w.remoteKey(); check(!w.remoteSet("neu;neuneuneu") && !w.trialActive() && w.trialResult().find("abgelehnt") != std::string::npos, "Unverschluesseltes abgelehnt"); }
  { WifiSetupClass w; boot(w); w.forcePortal(); const String url = WifiSetupClass::portalUrl();
    check(url == "http://4.3.2.1" && WiFi.ap_address == "4.3.2.1", "Portal unter einer oeffentlichen Adresse");
    check(DNSServer::name == "*" && DNSServer::address == WiFi.ap_address, "jeder Name fuehrt zum Portal");
    check(WiFi.dhcp_url == url, "Adresse per DHCP-Option 114");
    WebServer::not_found(); check(WebServer::code == 302 && WebServer::location == url + "/", "unbekannte Seite: Umleitung zum Portal"); }
  { WifiSetupClass w; boot(w); WiFiSim::scans = 0; WiFiSim::scan_refused = 2; WebServer::args.clear(); w.forcePortal(); run(w, 100);
    WebServer::pages["/config"](); check(WebServer::code == 200 && WebServer::body.find("<option") == std::string::npos, "Konfiguration sofort da, auch ohne fertige Suche");
    run(w, 6000); WebServer::pages["/config"](); check(WiFiSim::scans == 1 && WebServer::body.find("Haus&#39;s") != std::string::npos && WebServer::body.find("Nachbar") != std::string::npos, "danach mit den gefundenen WLANs, trotz abgelehnter Versuche");
    WebServer::pages["/config"](); run(w, 3000); check(WiFiSim::scans == 1, "Aufruf der Seite startet keine Suche");
    WebServer::args["scan"] = "1"; WebServer::pages["/config"](); check(WiFiSim::scans == 1 && WebServer::body.find("refresh") != std::string::npos, "neu suchen: erst antworten"); run(w, 100); check(WiFiSim::scans == 2, "dann suchen"); WebServer::args.clear();
    Client::open = true; Client::data = false; Listener::waiting = false; WebServer::_currentStatus = HC_WAIT_READ; WebServer::_statusChange = now_ms; run(w, 1000); check(Client::open, "leere Verbindung bleibt, solange niemand wartet");
    Listener::waiting = true; run(w, 20); check(!Client::open, "wartet jemand, wird sie beendet"); WebServer::_currentStatus = HC_NONE; }
  { WifiSetupClass w; boot(w); WiFi.networks.clear(); WiFi.linked = false; WiFiSim::scans = 0; run(w, 125000); check(w.portalActive() && WiFiSim::scans == 1, "WLAN weg: Suche beim Oeffnen");
    WiFi.networks = {{"alt", "altaltalt"}}; run(w, 60000); check(!w.portalActive() && WiFi.linked, "danach verbindet es sich von selbst wieder"); }
  bool safe = true, full = true;
  for(int n = 0; n < 8; n++) {   // the config must never be a mix of both
    { WifiSetupClass w; boot(w); w.tryWifi("neu", "neuneuneu"); run(w, 30000); writes_left = n; finish(w);
      if(n == 0) full = w.trialResult().find("Speichern") != std::string::npos && on_old(w);
      writes_left = 1000000; }
    WifiSetupClass w; w.loadConfig({"", "", "ESP"});
    String ssid = w.config().ssid, pass = w.config().password;
    safe = safe && ssid == nvs["ssid"] && pass == nvs["pass"] && !nvs.count("next") &&
           (n ? ssid == "neu" && pass == "neuneuneu" : ssid == "alt" && pass == "altaltalt");
  }
  check(safe, "Stromausfall nach jedem Schreibvorgang: SSID und Passwort passen immer zusammen");
  check(full, "Speichern schlaegt fehl: zurueck und gemeldet");
  { WifiSetupClass w; now_ms = 1000; WiFi = WiFiSim(); nvs.clear(); WiFi.networks = {{"alt", "altaltalt"}}; w.loadConfig({"alt", "altaltalt", "ESP"}); w.start(); run(w, 5000);
    check(!w.remoteKey() && w.trialResult().find("Passwort") != std::string::npos, "ohne eigenes AP-Passwort kein Wechsel per Funk"); }
  printf(errors ? "%d Fehler\n" : "alle Tests ok\n", errors);
  return errors != 0;
}
