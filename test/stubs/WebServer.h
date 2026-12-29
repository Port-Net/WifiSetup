// SPDX-FileCopyrightText: 2026 Christian Port
// SPDX-License-Identifier: MIT OR GPL-2.0-only
#pragma once
enum { HTTP_GET, HTTP_POST };
enum { HC_NONE, HC_WAIT_READ };
struct Client { static inline bool open, data; bool available() { return data; } void stop() { open = false; } };
struct Listener { static inline bool waiting; bool hasClient() { return waiting; } };
struct WebServer { static inline std::function<void()> not_found; static inline int code; static inline std::string location; WebServer(int) {} static inline std::map<std::string, std::function<void()>> pages; static inline std::map<std::string, String> args; static inline String body;
  static inline int _currentStatus; static inline uint32_t _statusChange; Client _c; Listener _server; Client& client() { return _c; }
  virtual ~WebServer() {} void on(const char* p, int, std::function<void()> f) { pages[p] = f; } void onNotFound(std::function<void()> f) { not_found = f; }
  void begin() {} void stop() {} virtual void handleClient() {} String arg(const String& n) { return args[n]; } bool hasArg(const String& n) { return args.count(n); }
  void send(int c, const char*, const String& b) { code = c; body = b; } void sendHeader(const char*, const String& v, bool) { location = v; } };
