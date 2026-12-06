#pragma once
#include <Arduino.h>

// Authentification des badges MIFARE Classic, résistante au clonage d'UID.
//
// Chaque badge enrôlé contient, dans le secteur 1 :
//   - bloc 4 : un secret aléatoire de 16 octets (seul son SHA-256 est stocké dans l'ESP32)
//   - bloc 5 : un compteur de passages, incrémenté à chaque accès
//   - bloc 7 : de nouvelles clés A/B, dérivées de l'UID par HMAC (une clé différente par badge)
//
// Un badge copié par son UID seul ne connaît ni la clé ni le secret.
// Une copie complète est détectée dès que le badge d'origine et la copie
// ont été utilisés : leurs compteurs ne concordent plus.
enum CardResult : uint8_t {
  CARD_OK,              // badge authentique, compteur incrémenté
  CARD_UNKNOWN,         // UID non enrôlé
  CARD_REVOKED,         // badge révoqué
  CARD_NOT_CLASSIC,     // pas une carte MIFARE Classic
  CARD_AUTH_FAIL,       // clé du secteur refusée : copie d'UID probable
  CARD_SECRET_MISMATCH, // secret différent : badge falsifié
  CARD_CLONE,           // compteur désynchronisé : copie complète détectée
  CARD_IO_ERROR         // badge retiré trop tôt
};

bool       rfidBegin();
bool       rfidOk();
bool       rfidPoll();                       // true si un nouveau badge est présenté
String     rfidUidHex();
const uint8_t* rfidUid();
uint8_t    rfidUidLen();
bool       rfidIsClassic();
CardResult rfidVerify(int& userIdx);         // vérifie le badge présenté
bool       rfidProvision(uint8_t secretHashOut[32]);  // enrôle le badge présenté
void       rfidHalt();
const char* cardResultText(CardResult r);
