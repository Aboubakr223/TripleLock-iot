#include "rfid_auth.h"
#include "triplelock_config.h"
#include "secrets.h"
#include "crypto_utils.h"
#include "storage.h"
#include <SPI.h>
#include <MFRC522.h>

static MFRC522 rfid(PIN_RC522_SS, PIN_RC522_RST);
static bool readerOk = false;

static const uint8_t SECRET_BLOCK  = 4;
static const uint8_t COUNTER_BLOCK = 5;
static const uint8_t TRAILER_BLOCK = 7;

bool rfidBegin() {
  SPI.begin(PIN_SPI_SCK, PIN_SPI_MISO, PIN_SPI_MOSI, PIN_RC522_SS);
  rfid.PCD_Init();
  delay(5);
  uint8_t v = rfid.PCD_ReadRegister(MFRC522::VersionReg);
  readerOk = (v != 0x00 && v != 0xFF);
  return readerOk;
}

bool rfidOk() { return readerOk; }

bool rfidPoll() {
  if (!readerOk) return false;
  return rfid.PICC_IsNewCardPresent() && rfid.PICC_ReadCardSerial();
}

String rfidUidHex()        { return toHex(rfid.uid.uidByte, rfid.uid.size); }
const uint8_t* rfidUid()   { return rfid.uid.uidByte; }
uint8_t rfidUidLen()       { return rfid.uid.size; }

bool rfidIsClassic() {
  MFRC522::PICC_Type t = MFRC522::PICC_GetType(rfid.uid.sak);
  return t == MFRC522::PICC_TYPE_MIFARE_1K || t == MFRC522::PICC_TYPE_MIFARE_4K;
}

void rfidHalt() {
  rfid.PICC_HaltA();
  rfid.PCD_StopCrypto1();
}

// Clés A et B propres à chaque badge : HMAC-SHA256(clé maître, UID)
static void deriveKeys(MFRC522::MIFARE_Key& a, MFRC522::MIFARE_Key& b) {
  uint8_t mac[32];
  hmacSha256((const uint8_t*)CARD_MASTER_SECRET, strlen(CARD_MASTER_SECRET),
             rfid.uid.uidByte, rfid.uid.size, mac);
  memcpy(a.keyByte, mac, 6);
  memcpy(b.keyByte, mac + 6, 6);
}

static bool authA(uint8_t block, MFRC522::MIFARE_Key& key) {
  return rfid.PCD_Authenticate(MFRC522::PICC_CMD_MF_AUTH_KEY_A, block, &key, &rfid.uid)
         == MFRC522::STATUS_OK;
}

static bool readBlock(uint8_t block, uint8_t out[16]) {
  uint8_t buf[18];
  uint8_t size = sizeof(buf);
  if (rfid.MIFARE_Read(block, buf, &size) != MFRC522::STATUS_OK) return false;
  memcpy(out, buf, 16);
  return true;
}

static bool writeBlock(uint8_t block, const uint8_t data[16]) {
  uint8_t tmp[16];
  memcpy(tmp, data, 16);
  return rfid.MIFARE_Write(block, tmp, 16) == MFRC522::STATUS_OK;
}

// Après un échec d'authentification, la carte se met en veille : on la réveille.
static bool reselect() {
  rfid.PCD_StopCrypto1();
  uint8_t atqa[2];
  uint8_t sz = sizeof(atqa);
  rfid.PICC_WakeupA(atqa, &sz);
  return rfid.PICC_Select(&rfid.uid) == MFRC522::STATUS_OK;
}

// Compteur : 4 octets + leur complément, pour détecter un bloc corrompu
static void encodeCounter(uint32_t c, uint8_t out[16]) {
  memset(out, 0, 16);
  uint32_t inv = ~c;
  memcpy(out, &c, 4);
  memcpy(out + 4, &inv, 4);
  out[8] = 'D'; out[9] = 'G';
}

static bool decodeCounter(const uint8_t in[16], uint32_t& c) {
  uint32_t inv;
  memcpy(&c, in, 4);
  memcpy(&inv, in + 4, 4);
  return inv == (uint32_t)~c;
}

CardResult rfidVerify(int& idx) {
  idx = findUserByUid(rfid.uid.uidByte, rfid.uid.size);
  if (idx < 0) return CARD_UNKNOWN;
  if (users[idx].revoked) return CARD_REVOKED;
  if (!rfidIsClassic()) return CARD_NOT_CLASSIC;

  MFRC522::MIFARE_Key ka, kb;
  deriveKeys(ka, kb);
  if (!authA(SECRET_BLOCK, ka)) return CARD_AUTH_FAIL;

  uint8_t secret[16], ctrBlock[16];
  if (!readBlock(SECRET_BLOCK, secret) || !readBlock(COUNTER_BLOCK, ctrBlock)) return CARD_IO_ERROR;

  uint8_t h[32];
  sha256(secret, sizeof(secret), h);
  if (!constTimeEq(h, users[idx].secretHash, 32)) return CARD_SECRET_MISMATCH;

  uint32_t c;
  if (!decodeCounter(ctrBlock, c)) return CARD_SECRET_MISMATCH;

  // c == stocké : normal. c == stocké + 1 : l'écriture précédente a abouti sur le
  // badge mais pas en mémoire (badge retiré trop tôt) : on resynchronise.
  // Tout autre écart : une autre carte porte le même secret.
  uint32_t stored = users[idx].counter;
  if (c != stored && c != stored + 1) return CARD_CLONE;

  uint8_t next[16], check[16];
  encodeCounter(c + 1, next);
  if (!writeBlock(COUNTER_BLOCK, next)) return CARD_IO_ERROR;
  if (!readBlock(COUNTER_BLOCK, check) || memcmp(check, next, 16) != 0) return CARD_IO_ERROR;

  users[idx].counter = c + 1;
  saveUsers();
  return CARD_OK;
}

bool rfidProvision(uint8_t secretHashOut[32]) {
  if (!rfidIsClassic()) return false;

  MFRC522::MIFARE_Key def, ka, kb;
  memset(def.keyByte, 0xFF, 6);
  deriveKeys(ka, kb);

  // Badge neuf (clé usine FFFFFFFFFFFF) ou déjà préparé par TripleLock (clé dérivée)
  bool authed = authA(TRAILER_BLOCK, def);
  if (!authed) {
    if (!reselect()) return false;
    authed = authA(TRAILER_BLOCK, ka);
  }
  if (!authed) return false;

  uint8_t secret[16], ctr[16];
  randomBytes(secret, sizeof(secret));
  encodeCounter(0, ctr);
  if (!writeBlock(SECRET_BLOCK, secret) || !writeBlock(COUNTER_BLOCK, ctr)) return false;

  // Bloc de queue : clé A + bits d'accès « transport » (FF 07 80 69) + clé B
  uint8_t trailer[16];
  memcpy(trailer, ka.keyByte, 6);
  trailer[6] = 0xFF; trailer[7] = 0x07; trailer[8] = 0x80; trailer[9] = 0x69;
  memcpy(trailer + 10, kb.keyByte, 6);
  if (!writeBlock(TRAILER_BLOCK, trailer)) return false;

  // Relecture avec la nouvelle clé pour confirmer
  if (!reselect() || !authA(SECRET_BLOCK, ka)) return false;
  uint8_t back[16];
  if (!readBlock(SECRET_BLOCK, back) || memcmp(back, secret, 16) != 0) return false;

  sha256(secret, sizeof(secret), secretHashOut);
  memset(secret, 0, sizeof(secret));
  return true;
}

const char* cardResultText(CardResult r) {
  switch (r) {
    case CARD_OK:              return "Badge authentique";
    case CARD_UNKNOWN:         return "Badge inconnu";
    case CARD_REVOKED:         return "Badge revoque";
    case CARD_NOT_CLASSIC:     return "Badge non supporte";
    case CARD_AUTH_FAIL:       return "Cle du badge refusee (copie d'UID probable)";
    case CARD_SECRET_MISMATCH: return "Secret du badge invalide";
    case CARD_CLONE:           return "Compteur desynchronise (copie detectee)";
    case CARD_IO_ERROR:        return "Lecture interrompue";
  }
  return "?";
}
