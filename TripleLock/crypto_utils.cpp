#include "crypto_utils.h"
#include "mbedtls/md.h"
#include <esp_random.h>

void sha256(const uint8_t* data, size_t len, uint8_t out[32]) {
  mbedtls_md(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), data, len, out);
}

// HMAC-SHA256 (RFC 2104), écrit à partir de SHA-256 : la fonction HMAC de mbedTLS
// n'existe plus dans le core ESP32 4.x, cette version marche sur les cores 3.x et 4.x.
void hmacSha256(const uint8_t* key, size_t keyLen,
                const uint8_t* data, size_t len, uint8_t out[32]) {
  const size_t B = 64;
  uint8_t k[B] = {0};
  if (keyLen > B) sha256(key, keyLen, k);
  else memcpy(k, key, keyLen);

  uint8_t* inner = (uint8_t*)malloc(B + len);
  if (!inner) { memset(out, 0, 32); return; }
  for (size_t i = 0; i < B; i++) inner[i] = k[i] ^ 0x36;
  memcpy(inner + B, data, len);
  uint8_t ih[32];
  sha256(inner, B + len, ih);
  free(inner);

  uint8_t outer[B + 32];
  for (size_t i = 0; i < B; i++) outer[i] = k[i] ^ 0x5c;
  memcpy(outer + B, ih, 32);
  sha256(outer, sizeof(outer), out);
  memset(k, 0, sizeof(k));
}

bool constTimeEq(const uint8_t* a, const uint8_t* b, size_t len) {
  uint8_t diff = 0;
  for (size_t i = 0; i < len; i++) diff |= a[i] ^ b[i];
  return diff == 0;
}

void randomBytes(uint8_t* out, size_t len) {
  esp_fill_random(out, len);
}

String toHex(const uint8_t* data, size_t len) {
  static const char HEX_CHARS[] = "0123456789ABCDEF";
  String s;
  s.reserve(len * 2);
  for (size_t i = 0; i < len; i++) {
    s += HEX_CHARS[data[i] >> 4];
    s += HEX_CHARS[data[i] & 0x0F];
  }
  return s;
}

String sanitizeText(const String& in) {
  String out;
  out.reserve(in.length());
  for (size_t i = 0; i < in.length(); i++) {
    char c = in[i];
    if ((uint8_t)c < 32 || c == 127) continue;
    if (strchr("<>\"'&;\\`", c)) continue;
    out += c;
  }
  out.trim();
  while (out.length() && strchr("=+-@", out[0])) out.remove(0, 1);
  return out;
}
