#pragma once
enum { HTTP_GET, HTTP_POST };
struct WebServer { WebServer(int) {} void on(const char*, int, std::function<void()>) {} void onNotFound(std::function<void()>) {}
  void begin() {} void stop() {} void handleClient() {} String arg(const String&) { return ""; } bool hasArg(const String&) { return false; }
  void send(int, const char*, const String&) {} void sendHeader(const char*, const String&, bool) {} };
