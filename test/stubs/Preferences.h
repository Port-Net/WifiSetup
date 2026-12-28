// SPDX-FileCopyrightText: 2026 Christian Port
// SPDX-License-Identifier: MIT OR GPL-2.0-only
#pragma once
#include "Arduino.h"
extern std::map<std::string, String> nvs;
extern int writes_left;
struct Preferences { bool begin(const char*, bool) { return true; } void end() {} bool isKey(const char* k) { return nvs.count(k); }
  String getString(const char* k, const char* d) { return nvs.count(k) ? nvs[k] : String(d); } 
  // writes_left: simulated power cut (or full NVS) after so many writes
  bool write() { if(!writes_left) return false; writes_left--; return true; }
  size_t putString(const char* k, const String& v) { if(!write()) return 0; nvs[k] = v; return v.size(); }
  size_t putBytes(const char* k, const void* d, size_t n) { if(!write()) return 0; nvs[k] = String(std::string((const char*)d, n)); return n; }
  size_t getBytes(const char* k, void* d, size_t n) { if(!nvs.count(k) || nvs[k].size() > n) return 0; memcpy(d, nvs[k].data(), nvs[k].size()); return nvs[k].size(); }
  bool remove(const char* k) { if(!write()) return false; return nvs.erase(k); }
  uint8_t getUChar(const char*, int d) { return d; } void putUChar(const char*, int) {} };
