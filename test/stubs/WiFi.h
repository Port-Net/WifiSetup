// SPDX-FileCopyrightText: 2026 Christian Port
// SPDX-License-Identifier: MIT OR GPL-2.0-only
#pragma once
#include "Arduino.h"
enum wl_status_t { WL_IDLE_STATUS, WL_NO_SSID_AVAIL, WL_CONNECTED, WL_CONNECT_FAILED, WL_DISCONNECTED };
enum { WIFI_SCAN_RUNNING = -1, WIFI_SCAN_FAILED = -2 };
enum { WIFI_STA, WIFI_AP_STA, WIFI_ALL_CHANNEL_SCAN };
struct WiFiSim {
  std::map<std::string, std::string> networks;   // reachable networks and their passwords
  std::string ssid, pass;                        // currently requested
  bool wanted = false, linked = false, ap = false;
  uint32_t linked_at = 0, down_at = 0;
  void update() {   // connecting takes 3 s, disconnecting 50 ms
    bool possible = wanted && networks.count(ssid) && networks[ssid] == pass;
    if(!possible && linked && millis() >= down_at) linked = false;
    if(possible && !linked && millis() - linked_at >= 3000) linked = true;
  }
  wl_status_t status() { update(); return linked ? WL_CONNECTED : wanted && !networks.count(ssid) ? WL_NO_SSID_AVAIL : WL_DISCONNECTED; }
  wl_status_t begin(const char* s, const char* p) { ssid = s; pass = p; wanted = true; linked = false; linked_at = millis(); return WL_DISCONNECTED; }
  void disconnect(bool, bool) { wanted = false; down_at = millis() + 50; }
  void persistent(bool) {} void setHostname(const char*) {} void mode(int) {} void setScanMethod(int) {} void setAutoReconnect(bool) {}
  std::string ap_address, dhcp_url;   // dhcp_url: DHCP option 114, can only be set while the AP is up
  struct ApSim { WiFiSim* w; bool enableDhcpCaptivePortal() { if(w->ap) w->dhcp_url = "http://" + w->ap_address; return w->ap; } } AP{this};
  WiFiSim& operator=(const WiFiSim& o) { networks = o.networks; ssid = o.ssid; pass = o.pass; wanted = o.wanted; linked = o.linked; ap = o.ap;
    linked_at = o.linked_at; down_at = o.down_at; ap_address = o.ap_address; dhcp_url = o.dhcp_url; return *this; }
  void softAPConfig(IPAddress a, IPAddress, IPAddress) { ap_address = a.toString(); } void softAP(const char*, const char*) { ap = true; }
  void softAPdisconnect(bool) { ap = false; } int softAPgetStationNum() { return 0; }
  IPAddress localIP() { return IPAddress(); } 
  static inline int scans, scan_refused; static inline uint32_t scan_end;   // a scan takes 4 s; waiting for it is an error
  int scanNetworks(bool async) { if(!async) abort(); if(scan_refused) { scan_refused--; return WIFI_SCAN_FAILED; } scans++; scan_end = millis() + 4000; return WIFI_SCAN_RUNNING; }
  int scanComplete() { return millis() < scan_end ? (int)WIFI_SCAN_RUNNING : 2; } void scanDelete() {}
  String SSID(int i) { return i ? "Nachbar" : "Haus's"; } long RSSI(int) { return 0; }
};
extern WiFiSim WiFi;
