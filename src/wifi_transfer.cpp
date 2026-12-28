// SPDX-FileCopyrightText: 2026 Christian Port
// SPDX-License-Identifier: MIT OR GPL-2.0-only
#include "wifi_transfer.h"
#include <string.h>
#include <psa/crypto.h>
#include <mbedtls/base64.h>

#if !defined(PSA_WANT_ECC_MONTGOMERY_255) || !defined(PSA_WANT_ALG_ECDH) || !defined(PSA_WANT_ALG_HMAC) || \
    !defined(PSA_WANT_ALG_SHA_256) || !defined(PSA_WANT_ALG_GCM)
#error "WifiTransfer needs X25519, HMAC-SHA256 and AES-GCM in mbedTLS"
#endif

static constexpr size_t PUBLIC_SIZE = 32, PLAIN_SIZE = 98, TAG_SIZE = 16, KEY_SIZE = 32, NONCE_SIZE = 12;
static constexpr size_t MESSAGE_SIZE = PUBLIC_SIZE + PLAIN_SIZE + TAG_SIZE;
static const char INFO[] = "WifiSetup v1";

static void wipe(void* data, size_t size) {
  volatile uint8_t* p = (volatile uint8_t*)data;
  while(size--) {
    *p++ = 0;
  }
}

static bool hmac(const uint8_t* key, size_t key_size, const uint8_t* data, size_t size, uint8_t out[32]) {
  psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
  psa_set_key_usage_flags(&attributes, PSA_KEY_USAGE_SIGN_MESSAGE);
  psa_set_key_algorithm(&attributes, PSA_ALG_HMAC(PSA_ALG_SHA_256));
  psa_set_key_type(&attributes, PSA_KEY_TYPE_HMAC);
  psa_key_id_t id = 0;
  if(psa_import_key(&attributes, key, key_size, &id) != PSA_SUCCESS) {
    return false;
  }
  size_t length = 0;
  psa_status_t status = psa_mac_compute(id, PSA_ALG_HMAC(PSA_ALG_SHA_256), data, size, out, 32, &length);
  psa_destroy_key(id);
  return status == PSA_SUCCESS && length == 32;
}

// HKDF-SHA256 (RFC 5869) for 44 bytes. Done with HMAC because the Arduino core is built without PSA_ALG_HKDF.
static bool derive(const uint8_t secret[32], const char* salt, const uint8_t* device, const uint8_t* sender,
                   uint8_t out[KEY_SIZE + NONCE_SIZE]) {
  uint8_t prk[32], block[32 + sizeof(INFO) - 1 + 2 * PUBLIC_SIZE + 1], t[32];
  uint8_t* info = block + 32;
  memcpy(info, INFO, sizeof(INFO) - 1);
  memcpy(info + sizeof(INFO) - 1, device, PUBLIC_SIZE);
  memcpy(info + sizeof(INFO) - 1 + PUBLIC_SIZE, sender, PUBLIC_SIZE);
  bool ok = hmac((const uint8_t*)salt, strlen(salt), secret, 32, prk);
  block[sizeof(block) - 1] = 1;
  ok = ok && hmac(prk, sizeof(prk), info, sizeof(block) - 32, t);
  if(ok) {
    memcpy(out, t, 32);
    memcpy(block, t, 32);
    block[sizeof(block) - 1] = 2;
    ok = hmac(prk, sizeof(prk), block, sizeof(block), t);
    memcpy(out + 32, t, NONCE_SIZE);
  }
  wipe(prk, sizeof(prk));
  wipe(block, sizeof(block));
  wipe(t, sizeof(t));
  return ok;
}

static bool decrypt(const uint8_t* key_nonce, const uint8_t* data, uint8_t plain[PLAIN_SIZE]) {
  psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
  psa_set_key_usage_flags(&attributes, PSA_KEY_USAGE_DECRYPT);
  psa_set_key_algorithm(&attributes, PSA_ALG_GCM);
  psa_set_key_type(&attributes, PSA_KEY_TYPE_AES);
  psa_key_id_t id = 0;
  if(psa_import_key(&attributes, key_nonce, KEY_SIZE, &id) != PSA_SUCCESS) {
    return false;
  }
  size_t length = 0;
  psa_status_t status = psa_aead_decrypt(id, PSA_ALG_GCM, key_nonce + KEY_SIZE, NONCE_SIZE, nullptr, 0,
                                         data, PLAIN_SIZE + TAG_SIZE, plain, PLAIN_SIZE, &length);
  psa_destroy_key(id);
  return status == PSA_SUCCESS && length == PLAIN_SIZE;
}

// length byte + field; no zero bytes inside, they would shorten the string unnoticed
static bool read_field(const uint8_t* data, size_t max, char* out) {
  size_t length = data[0];
  if(length > max || memchr(data + 1, 0, length)) {
    return false;
  }
  memcpy(out, data + 1, length);
  out[length] = '\0';
  return true;
}

bool WifiTransfer::newKey(char text[KEY_TEXT_SIZE]) {
  clear();
  text[0] = '\0';
  if(psa_crypto_init() != PSA_SUCCESS) {
    return false;
  }
  psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
  psa_set_key_usage_flags(&attributes, PSA_KEY_USAGE_DERIVE);
  psa_set_key_algorithm(&attributes, PSA_ALG_ECDH);
  psa_set_key_type(&attributes, PSA_KEY_TYPE_ECC_KEY_PAIR(PSA_ECC_FAMILY_MONTGOMERY));
  psa_set_key_bits(&attributes, 255);
  psa_key_id_t id = 0;
  if(psa_generate_key(&attributes, &id) != PSA_SUCCESS) {
    return false;
  }
  _key = id;
  size_t length = 0, written = 0;
  if(psa_export_public_key(id, _public, sizeof(_public), &length) != PSA_SUCCESS || length != PUBLIC_SIZE ||
     mbedtls_base64_encode((unsigned char*)text, KEY_TEXT_SIZE, &written, _public, PUBLIC_SIZE)) {
    clear();
    text[0] = '\0';
    return false;
  }
  return true;
}

void WifiTransfer::clear() {
  if(_key) {
    psa_destroy_key(_key);
    _key = 0;
  }
}

WifiTransfer::Result WifiTransfer::open(const char* message, const char* ap_password, char ssid[33], char password[65]) {
  ssid[0] = password[0] = '\0';
  if(!_key) {
    return Result::NO_KEY;
  }
  uint8_t data[MESSAGE_SIZE], secret[32], key_nonce[KEY_SIZE + NONCE_SIZE], plain[PLAIN_SIZE];
  size_t length = 0;
  bool ok = !mbedtls_base64_decode(data, sizeof(data), &length, (const unsigned char*)message, strlen(message)) &&
            length == sizeof(data);
  ok = ok && psa_raw_key_agreement(PSA_ALG_ECDH, _key, data, PUBLIC_SIZE, secret, sizeof(secret), &length) == PSA_SUCCESS &&
       length == sizeof(secret);
  clear();
  ok = ok && derive(secret, ap_password, _public, data, key_nonce) && decrypt(key_nonce, data + PUBLIC_SIZE, plain) &&
       read_field(plain, 32, ssid) && read_field(plain + 33, 64, password);
  size_t pass_length = ok ? strlen(password) : 0;
  ok = ok && ssid[0] && (!pass_length || pass_length >= 8);   // empty: open network
  wipe(secret, sizeof(secret));
  wipe(key_nonce, sizeof(key_nonce));
  wipe(plain, sizeof(plain));
  if(!ok) {
    wipe(ssid, 33);
    wipe(password, 65);
    return Result::INVALID;
  }
  return Result::OK;
}
