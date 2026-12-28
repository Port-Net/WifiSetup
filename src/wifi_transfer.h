// SPDX-FileCopyrightText: 2026 Christian Port
// SPDX-License-Identifier: MIT OR GPL-2.0-only
#pragma once
// Encrypted transfer of WiFi credentials over an untrusted channel (MQTT without TLS). No Arduino dependency,
// so it can be tested on a PC (test/).
//
// The device sends a one-time X25519 public key. The sender answers with
//   base64( sender public key [32] | AES-256-GCM ciphertext [98] | tag [16] )
// Key and nonce: HKDF-SHA256, salt = password of the setup AP, input = X25519 shared secret,
// info = "WifiSetup v1" | device public key | sender public key, 32 byte key + 12 byte nonce.
// Plaintext, always 98 bytes: ssid length | ssid [32] | password length | password [64], padded with zeros.
//
// Somebody who only listens learns nothing. The AP password proves that the sender may change the WiFi. Somebody
// who can replace messages on the broker could try AP passwords offline, so it should not be a trivial one.
#include <stddef.h>
#include <stdint.h>

class WifiTransfer {
public:
  static constexpr size_t KEY_TEXT_SIZE = 45;   // base64 of 32 bytes + terminator
  enum class Result : uint8_t { OK, NO_KEY, INVALID };

  // Create a new key pair, an older one becomes invalid. Writes the public key as base64.
  bool newKey(char text[KEY_TEXT_SIZE]);
  bool hasKey() const { return _key != 0; }
  // Decrypt a message. The key is used up, no matter if this succeeds.
  Result open(const char* message, const char* ap_password, char ssid[33], char password[65]);
  void clear();

private:
  uint32_t _key = 0;   // psa_key_id_t
  uint8_t _public[32];
};
