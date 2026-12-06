#pragma once
#include <Arduino.h>

// SHA-256 et HMAC-SHA256 (accélération matérielle de l'ESP32 via mbedTLS)
void sha256(const uint8_t* data, size_t len, uint8_t out[32]);
void hmacSha256(const uint8_t* key, size_t keyLen,
                const uint8_t* data, size_t len, uint8_t out[32]);

// Comparaison en temps constant : le temps de réponse ne révèle pas
// à quel octet la comparaison a échoué (protection contre les attaques temporelles).
bool constTimeEq(const uint8_t* a, const uint8_t* b, size_t len);

// Octets aléatoires issus du générateur matériel de l'ESP32
void randomBytes(uint8_t* out, size_t len);

String toHex(const uint8_t* data, size_t len);

// Nettoie un texte venant de l'extérieur (nom, identifiant) :
// retire les caractères de contrôle, HTML, le séparateur du journal (;)
// et les préfixes d'injection de formule CSV (= + - @).
String sanitizeText(const String& in);
