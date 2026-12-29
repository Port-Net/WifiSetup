// SPDX-FileCopyrightText: 2026 Christian Port
// SPDX-License-Identifier: MIT OR GPL-2.0-only
#pragma once
enum { HTTP_GET, HTTP_POST };
struct WebServer { static inline std::function<void()> not_found; static inline int code; static inline std::string location; WebServer(int) {} void on(const char*, int, std::function<void()>) {} void onNotFound(std::function<void()> f) { not_found = f; }
  void begin() {} void stop() {} void handleClient() {} String arg(const String&) { return ""; } bool hasArg(const String&) { return false; }
  void send(int c, const char*, const String&) { code = c; } void sendHeader(const char*, const String& v, bool) { location = v; } };
