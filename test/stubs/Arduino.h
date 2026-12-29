// SPDX-FileCopyrightText: 2026 Christian Port
// SPDX-License-Identifier: MIT OR GPL-2.0-only
// Just enough Arduino to run wifi_setup.cpp on a PC, with a simulated WiFi.
#pragma once
#include <stdint.h>
#include <string.h>
#include <functional>
#include <map>
#include <string>
#define F(x) x
#define FPSTR(x) x
#define PROGMEM
#define LOW 0
#define HIGH 1
#define INPUT_PULLUP 0
#define INPUT_PULLDOWN 0
struct String : std::string {
  String() {}
  String(const char* s) : std::string(s) {}
  String(const std::string& s) : std::string(s) {}
  String& operator+=(const char* s) { append(s); return *this; }
  String& operator+=(const String& s) { append(s); return *this; }
  String& operator+=(char c) { push_back(c); return *this; }
  String& operator+=(long v) { append(std::to_string(v)); return *this; }
  String& operator+=(unsigned long v) { append(std::to_string(v)); return *this; }
  String& operator+=(int v) { append(std::to_string(v)); return *this; }
  String& operator+=(unsigned char v) { append(std::to_string(v)); return *this; }
  String substring(size_t a, size_t b) const { return String(substr(a, b - a)); }
  void trim() {}
};
inline String operator+(const String& a, const char* b) { return String((const std::string&)a + b); }
inline String operator+(const String& a, const String& b) { return String((const std::string&)a + (const std::string&)b); }
struct Print { void print(const char* s) { printf("%s", s); } void println(const char* s) { printf("%s\n", s); } };
extern uint32_t now_ms;
inline uint32_t millis() { return now_ms; }
inline void delay(uint32_t ms) { now_ms += ms; }
inline int digitalRead(int) { return HIGH; }
inline void pinMode(int, int) {}
#define ESP_IDF_VERSION_VAL(a, b, c) ((a) << 16 | (b) << 8 | (c))
#define ESP_IDF_VERSION ESP_IDF_VERSION_VAL(6, 1, 1)
struct IPAddress { int b[4]; IPAddress(int a = 0, int c = 0, int d = 0, int e = 0) : b{a, c, d, e} {}
  String toString() const { return std::to_string(b[0]) + "." + std::to_string(b[1]) + "." + std::to_string(b[2]) + "." + std::to_string(b[3]); } };
struct ESPClass { void restart() { restarts++; } int restarts = 0; };
extern ESPClass ESP;
