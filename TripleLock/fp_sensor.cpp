#include "fp_sensor.h"
#include "triplelock_config.h"
#include <Adafruit_Fingerprint.h>

static HardwareSerial fpSerial(2);
static Adafruit_Fingerprint finger(&fpSerial);
static bool ok = false;

bool fpBegin() {
  fpSerial.begin(FP_BAUD, SERIAL_8N1, PIN_FP_RX, PIN_FP_TX);
  finger.begin(FP_BAUD);
  ok = finger.verifyPassword();
  return ok;
}

bool fpReady() { return ok; }

int fpScan(uint16_t& id, uint16_t& confidence) {
  if (!ok) return -2;
  uint8_t p = finger.getImage();
  if (p == FINGERPRINT_NOFINGER) return 0;
  if (p != FINGERPRINT_OK) return -2;
  if (finger.image2Tz(1) != FINGERPRINT_OK) return -1;   // image floue : compte comme refus
  p = finger.fingerSearch();
  if (p == FINGERPRINT_OK) {
    id = finger.fingerID;
    confidence = finger.confidence;
    return 1;
  }
  if (p == FINGERPRINT_NOTFOUND) return -1;
  return -2;
}

uint8_t fpCapture(uint8_t slot) {
  if (!ok) return FINGERPRINT_PACKETRECIEVEERR;
  uint8_t p = finger.getImage();
  if (p != FINGERPRINT_OK) return p;
  return finger.image2Tz(slot);
}

bool fpNoFinger() {
  return ok && finger.getImage() == FINGERPRINT_NOFINGER;
}

bool fpStoreModel(uint16_t id) {
  if (!ok) return false;
  if (finger.createModel() != FINGERPRINT_OK) return false;
  return finger.storeModel(id) == FINGERPRINT_OK;
}

bool fpDelete(uint16_t id) {
  if (!ok || id == 0) return false;
  return finger.deleteModel(id) == FINGERPRINT_OK;
}
