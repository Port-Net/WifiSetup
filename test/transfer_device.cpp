// SPDX-FileCopyrightText: 2026 Christian Port
// SPDX-License-Identifier: MIT OR GPL-2.0-only
// Device side for test_transfer.py: prints a key, reads one message per line, answers with the result.
#include <iostream>
#include <string>
#include "../src/wifi_transfer.h"
int main(int, char** argv) {
  WifiTransfer t;
  char key[WifiTransfer::KEY_TEXT_SIZE], ssid[33], password[65];
  std::string line;
  while(std::getline(std::cin, line)) {
    if(line == "new") {
      std::cout << (t.newKey(key) ? key : "ERROR") << std::endl;
    } else {
      auto r = t.open(line.c_str(), argv[1], ssid, password);
      std::cout << (int)r << "|" << ssid << "|" << password << std::endl;
    }
  }
}
