/*
 * TripleLock — terminal de contrôle d'accès IoT à double authentification
 * Badge RFID MIFARE (anti-clonage) + empreinte digitale AS608, ESP32.
 *
 * Fichiers :
 *   triplelock_config.h  broches et réglages
 *   secrets.h         WiFi, mot de passe admin, clé maître (non commité)
 *   rfid_auth.*       badges : clés dérivées, secret, compteur anti-rejeu
 *   fp_sensor.*       capteur d'empreintes
 *   feedback.*        LED RGB et buzzer non bloquants
 *   oled_ui.*         écrans de l'OLED
 *   storage.*         utilisateurs (NVS) et journal d'audit (LittleFS)
 *   web_admin.*       serveur web, API REST, WebSocket, sessions
 *   web_ui.h          interface d'administration (HTML/JS)
 */

#include <WiFi.h>
#include <ESPmDNS.h>
#include <ArduinoJson.h>
#include <Adafruit_Fingerprint.h>   // codes FINGERPRINT_OK / FINGERPRINT_NOFINGER
#include <time.h>
#include <esp_system.h>

#include "triplelock_config.h"
#include "secrets.h"
#include "crypto_utils.h"
#include "storage.h"
#include "feedback.h"
#include "oled_ui.h"
#include "rfid_auth.h"
#include "fp_sensor.h"
#include "web_admin.h"
#include "app_api.h"

// =====================================================================
//  État de l'application
// =====================================================================
enum AppState : uint8_t { ST_IDLE, ST_WAIT_FINGER, ST_GRANTED, ST_DENIED, ST_LOCKDOWN, ST_ENROLL };
enum EnrollStep : uint8_t { EN_BADGE, EN_FINGER1, EN_LIFT, EN_FINGER2 };

static SemaphoreHandle_t appMutex;

static AppState state = ST_IDLE;
static uint32_t stateSince = 0;
static int      curUser = -1;

// écran de résultat (autorisé / refusé / clone)
static Icon     resIcon = IC_NONE;
static String   resTitle, resLine2, resLine3;
static bool     resInvert = false;
static uint32_t resDuration = RESULT_SCREEN_MS;

// anti force brute (persistant : un redémarrage ne remet pas les compteurs à zéro)
static uint8_t  fails = 0;
static uint8_t  lockLevel = 0;
static bool     lockActive = false;
static bool     manualLock = false;
static uint32_t lockUntil = 0;
static bool     pendingLock = false;
static String   pendingLockReason;
static bool     intrusionLogged = false;
static uint32_t alarmUntil = 0;

// présence (PIR)
static bool     present = false;
static uint32_t lastMotion = 0, presenceStart = 0, lastActivity = 0;
static bool     loiterAlerted = false;

// réseau
static bool     wifiUp = false, mdnsStarted = false;

// enrôlement
struct Enroll {
  bool       active = false;
  EnrollStep step = EN_BADGE;
  uint8_t    phase = 0;          // 0 = doigt principal, 1 = doigt de contrainte
  bool       withDuress = false;
  String     name;
  Role       role = ROLE_RESIDENT;
  uint8_t    uid[10] = {0};
  uint8_t    uidLen = 0;
  uint8_t    secretHash[32] = {0};
  uint16_t   fingerId = 0, duressId = 0;
  uint32_t   stepSince = 0;
  String     msg;
  bool       done = false;
};
static Enroll en;

// rafraîchissements
static bool     screenDirty = true, statusDirty = true;
static uint32_t lastScreen = 0, lastStatusPush = 0, lastRfidPoll = 0, lastFpPoll = 0;

// =====================================================================
//  Utilitaires
// =====================================================================
static const char* stateName(AppState s) {
  switch (s) {
    case ST_IDLE:        return "IDLE";
    case ST_WAIT_FINGER: return "WAIT_FINGER";
    case ST_GRANTED:     return "GRANTED";
    case ST_DENIED:      return "DENIED";
    case ST_LOCKDOWN:    return "LOCKDOWN";
    case ST_ENROLL:      return "ENROLL";
  }
  return "?";
}

static String clockString() {
  struct tm t;
  if (!getLocalTime(&t, 0)) return "-";
  char buf[20];
  strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &t);
  return String(buf);
}

static String fmtDuration(uint32_t s) {
  char buf[8];
  snprintf(buf, sizeof(buf), "%02lu:%02lu", (unsigned long)(s / 60), (unsigned long)(s % 60));
  return String(buf);
}

static void setState(AppState s) {
  state = s;
  stateSince = millis();
  screenDirty = statusDirty = true;
  switch (s) {
    case ST_IDLE:        fbSetMode(FB_IDLE);     break;
    case ST_WAIT_FINGER: fbSetMode(FB_BADGE_OK); break;
    case ST_GRANTED:     fbSetMode(FB_GRANTED);  break;
    case ST_DENIED:      fbSetMode(FB_DENIED);   break;
    case ST_LOCKDOWN:    fbSetMode(FB_LOCKDOWN); break;
    case ST_ENROLL:      fbSetMode(FB_ENROLL);   break;
  }
}

static void showResult(AppState st, Icon icon, const String& title, const String& l2,
                       const String& l3, bool invert, uint32_t duration) {
  resIcon = icon; resTitle = title; resLine2 = l2; resLine3 = l3;
  resInvert = invert; resDuration = duration;
  setState(st);
}

static void persistSecurity() {
  prefPutU32("fails", fails);
  prefPutU32("lockLvl", lockLevel);
  prefPutBool("lockAct", lockActive);
  prefPutBool("manLock", manualLock);
}

// 30 s, 60 s, 120 s... plafonné à LOCKDOWN_MAX_S
static uint32_t lockDurationFor(uint8_t level) {
  uint32_t d = LOCKDOWN_BASE_S << (level > 5 ? 5 : level);
  return d > LOCKDOWN_MAX_S ? LOCKDOWN_MAX_S : d;
}

static void startLockdown(const String& reason) {
  uint32_t d = lockDurationFor(lockLevel);
  lockActive = true;
  manualLock = false;
  lockUntil = millis() + d * 1000UL;
  if (lockLevel < 10) lockLevel++;
  intrusionLogged = false;
  alarmUntil = 0;
  persistSecurity();
  logEvent("LOCKDOWN", "", reason + " - verrouillage " + String(d) + " s");
  setState(ST_LOCKDOWN);
}

static void registerFailure(const String& reason) {
  fails++;
  if (fails >= MAX_FAILS_BEFORE_LOCK) {
    fails = 0;
    pendingLock = true;
    pendingLockReason = reason;
  }
  persistSecurity();
}

static void registerSuccess() {
  fails = 0;
  lockLevel = 0;
  persistSecurity();
}

static void broadcastEnroll() {
  JsonDocument d;
  d["type"] = "enroll";
  d["active"] = en.active;
  d["step"] = en.active ? (int)en.step + 1 + en.phase * 3 : 0;
  d["steps"] = en.withDuress ? 7 : 4;
  d["msg"] = en.msg;
  d["done"] = en.done;
  String out;
  serializeJson(d, out);
  webBroadcast(out);
}

// =====================================================================
//  Badge et empreinte
// =====================================================================
static void handleBadge() {
  lastActivity = millis();
  presenceStart = millis();        // une tentative remet à zéro la détection de rôdeur
  String uidHex = rfidUidHex();
  int idx = -1;
  CardResult r = rfidVerify(idx);
  rfidHalt();
  String who = idx >= 0 ? String(users[idx].name) : String("");

  switch (r) {
    case CARD_OK:
      curUser = idx;
      fbPlay(SND_BADGE);
      setState(ST_WAIT_FINGER);
      return;

    case CARD_UNKNOWN:
      logEvent("BADGE_INCONNU", "", "UID " + uidHex);
      registerFailure("Badges inconnus repetes");
      fbPlay(SND_DENIED);
      showResult(ST_DENIED, IC_CROSS, "Refuse", "Badge inconnu", "", false, RESULT_SCREEN_MS);
      return;

    case CARD_REVOKED:
      logEvent("BADGE_REVOQUE", who, "UID " + uidHex);
      registerFailure("Badge revoque presente");
      fbPlay(SND_DENIED);
      showResult(ST_DENIED, IC_CROSS, "Refuse", "Badge revoque", "", false, RESULT_SCREEN_MS);
      return;

    case CARD_NOT_CLASSIC:
      logEvent("BADGE_NON_SUPPORTE", who, "UID " + uidHex);
      fbPlay(SND_DENIED);
      showResult(ST_DENIED, IC_CROSS, "Refuse", "Badge non", "supporte", false, RESULT_SCREEN_MS);
      return;

    case CARD_AUTH_FAIL:
    case CARD_SECRET_MISMATCH:
      // Copie d'UID : on alerte, mais on ne révoque pas le vrai badge
      // (sinon un attaquant pourrait bloquer n'importe qui en copiant son UID).
      logEvent("CLONE", who, String(cardResultText(r)) + " - UID " + uidHex);
      registerFailure("Badge falsifie");
      fbPlay(SND_CLONE);
      showResult(ST_DENIED, IC_WARN, "BADGE CLONE", "Acces refuse", "Alerte envoyee", true, CLONE_SCREEN_MS);
      fbSetMode(FB_CLONE);
      return;

    case CARD_CLONE:
      // Deux cartes portent le même secret : on révoque le badge, l'admin devra le réenrôler.
      users[idx].revoked = true;
      saveUsers();
      logEvent("CLONE", who, String(cardResultText(r)) + " - UID " + uidHex);
      logEvent("REVOCATION", who, "Badge revoque automatiquement apres detection de copie");
      registerFailure("Copie de badge detectee");
      fbPlay(SND_CLONE);
      showResult(ST_DENIED, IC_WARN, "BADGE CLONE", "Badge revoque", "Alerte envoyee", true, CLONE_SCREEN_MS);
      fbSetMode(FB_CLONE);
      return;

    case CARD_IO_ERROR:
      fbPlay(SND_ERROR);
      showResult(ST_DENIED, IC_CARD, "Lecture", "interrompue", "Reessayez", false, RESULT_SCREEN_MS);
      return;
  }
}

static void grantAccess(bool duress) {
  registerSuccess();
  String who = users[curUser].name;
  if (duress) {
    // Le terminal réagit exactement comme pour un accès normal : seul l'admin est alerté.
    logEvent("CONTRAINTE", who, "Doigt de contrainte utilise : alerte silencieuse");
  } else {
    logEvent("ACCES_OK", who, "Badge + empreinte");
  }
  fbPlay(SND_GRANTED);
  showResult(ST_GRANTED, IC_CHECK, "Bienvenue", who, "Acces autorise", false, RESULT_SCREEN_MS);
}

static void denyFinger(const String& detail) {
  logEvent("ACCES_REFUSE", users[curUser].name, detail);
  registerFailure("Empreintes refusees");
  fbPlay(SND_DENIED);
  showResult(ST_DENIED, IC_CROSS, "Refuse", "Empreinte", "non reconnue", false, RESULT_SCREEN_MS);
}

static void runWaitFinger(uint32_t now) {
  if (now - stateSince > FINGER_TIMEOUT_MS) {
    logEvent("ACCES_REFUSE", users[curUser].name, "Delai depasse pour l'empreinte");
    registerFailure("Delais d'empreinte depasses");
    fbPlay(SND_DENIED);
    showResult(ST_DENIED, IC_CROSS, "Refuse", "Delai depasse", "", false, RESULT_SCREEN_MS);
    return;
  }
  if (now - lastFpPoll < 150) return;
  lastFpPoll = now;

  uint16_t id = 0, conf = 0;
  int r = fpScan(id, conf);
  if (r == 0) return;                     // pas encore de doigt
  lastActivity = now;
  if (r == -2) return;                    // erreur de lecture : on réessaie
  if (r == -1 || conf < FP_MIN_CONFIDENCE) { denyFinger("Empreinte inconnue"); return; }

  const User& u = users[curUser];
  if (id == u.fingerId) grantAccess(false);
  else if (u.duressId && id == u.duressId) grantAccess(true);
  else denyFinger("Empreinte d'un autre utilisateur (#" + String(id) + ")");
}

// =====================================================================
//  Enrôlement (lancé depuis l'interface web)
// =====================================================================
static void enrollStep(EnrollStep s, const String& msg) {
  en.step = s;
  en.stepSince = millis();
  en.msg = msg;
  screenDirty = statusDirty = true;
  fbPlay(SND_STEP);
  broadcastEnroll();
}

static void enrollFail(const String& reason) {
  if (en.phase == 1 && en.fingerId) fpDelete(en.fingerId);  // empreinte principale déjà stockée
  logEvent("ENROLEMENT_ECHEC", en.name, reason);
  en.active = false;
  en.done = false;
  en.msg = "Echec : " + reason;
  broadcastEnroll();
  fbPlay(SND_ERROR);
  showResult(ST_DENIED, IC_CROSS, "Enrolement", "echoue", reason, false, RESULT_SCREEN_MS);
}

static void enrollFinish() {
  int slot = findFreeUserSlot();
  if (slot < 0) { enrollFail("Plus de place"); return; }
  User& u = users[slot];
  memset(&u, 0, sizeof(User));
  u.used = true;
  u.revoked = false;
  u.role = en.role;
  u.uidLen = en.uidLen;
  memcpy(u.uid, en.uid, en.uidLen);
  strlcpy(u.name, en.name.c_str(), sizeof(u.name));
  memcpy(u.secretHash, en.secretHash, 32);
  u.counter = 0;
  u.fingerId = en.fingerId;
  u.duressId = en.withDuress ? en.duressId : 0;
  saveUsers();

  String detail = "Badge " + toHex(en.uid, en.uidLen) + " + empreinte #" + String(en.fingerId);
  if (en.withDuress) detail += " + contrainte #" + String(en.duressId);
  logEvent("ENROLEMENT", en.name, detail);

  en.active = false;
  en.done = true;
  en.msg = "Utilisateur " + en.name + " ajoute";
  broadcastEnroll();
  fbPlay(SND_GRANTED);
  showResult(ST_GRANTED, IC_CHECK, "Ajoute", en.name, String(roleName(en.role)), false, RESULT_SCREEN_MS);
}

static void runEnroll(uint32_t now) {
  if (now - en.stepSince > ENROLL_STEP_TIMEOUT_MS) { enrollFail("Delai depasse"); return; }

  switch (en.step) {
    case EN_BADGE: {
      if (now - lastRfidPoll < 100) return;
      lastRfidPoll = now;
      if (!rfidPoll()) return;
      if (findUserByUid(rfidUid(), rfidUidLen()) >= 0) { rfidHalt(); enrollFail("Badge deja enregistre"); return; }
      if (!rfidIsClassic()) { rfidHalt(); enrollFail("Badge non MIFARE Classic"); return; }
      en.uidLen = rfidUidLen();
      memcpy(en.uid, rfidUid(), en.uidLen);
      bool ok = rfidProvision(en.secretHash);
      rfidHalt();
      if (!ok) { enrollFail("Ecriture du badge impossible"); return; }
      en.fingerId = findFreeFingerSlot();
      if (!en.fingerId) { enrollFail("Memoire d'empreintes pleine"); return; }
      enrollStep(EN_FINGER1, "Badge prepare. Posez le doigt sur le capteur");
      return;
    }
    case EN_FINGER1:
    case EN_FINGER2: {
      if (now - lastFpPoll < 150) return;
      lastFpPoll = now;
      uint8_t slot = en.step == EN_FINGER1 ? 1 : 2;
      uint8_t p = fpCapture(slot);
      if (p == FINGERPRINT_NOFINGER) return;
      if (p != FINGERPRINT_OK) { en.msg = "Image floue, reposez le doigt"; broadcastEnroll(); return; }
      if (slot == 1) { enrollStep(EN_LIFT, "Retirez le doigt"); return; }

      uint16_t id = en.phase == 0 ? en.fingerId : en.duressId;
      if (!fpStoreModel(id)) { enrollStep(EN_FINGER1, "Les deux images different. Reposez le doigt"); return; }
      if (en.phase == 0 && en.withDuress) {
        en.phase = 1;
        en.duressId = findFreeFingerSlot(en.fingerId);
        if (!en.duressId) { enrollFail("Memoire d'empreintes pleine"); return; }
        enrollStep(EN_FINGER1, "Doigt de CONTRAINTE : posez un autre doigt");
        return;
      }
      enrollFinish();
      return;
    }
    case EN_LIFT:
      if (now - lastFpPoll < 150) return;
      lastFpPoll = now;
      if (fpNoFinger()) enrollStep(EN_FINGER2, "Reposez le meme doigt");
      return;
  }
}

// =====================================================================
//  Présence, réseau, écran
// =====================================================================
static void updatePresence(uint32_t now) {
  if (now < PIR_WARMUP_MS) return;
  bool motion = digitalRead(PIN_PIR) == HIGH;
  if (motion) lastMotion = now;
  bool p = lastMotion != 0 && (now - lastMotion < PIR_HOLD_MS);

  if (p && !present) {
    present = true;
    presenceStart = now;
    loiterAlerted = false;
    screenDirty = statusDirty = true;
  } else if (!p && present) {
    present = false;
    screenDirty = statusDirty = true;
  }
  if (present) lastActivity = now;

  if (present && state == ST_IDLE && !loiterAlerted &&
      now - presenceStart > LOITER_ALERT_S * 1000UL) {
    loiterAlerted = true;
    logEvent("RODEUR", "", "Presence de plus de " + String(LOITER_ALERT_S) + " s sans authentification");
  }
}

static void updateWifi(uint32_t now) {
  static uint32_t lastCheck = 0;
  if (now - lastCheck < 1000) return;
  lastCheck = now;
  bool up = WiFi.status() == WL_CONNECTED;
  if (up && !wifiUp) {
    wifiUp = true;
    fbSetOffline(false);
    if (!mdnsStarted && MDNS.begin(HOSTNAME)) {
      MDNS.addService("http", "tcp", 80);
      mdnsStarted = true;
    }
    logEvent("WIFI_OK", "", "IP " + WiFi.localIP().toString() + " - http://" HOSTNAME ".local");
    screenDirty = statusDirty = true;
  } else if (!up && wifiUp) {
    wifiUp = false;
    fbSetOffline(true);
    logEvent("WIFI_PERDU", "", "Mode degrade : l'authentification locale reste active");
    screenDirty = statusDirty = true;
  }
}

static StatusBar makeStatusBar() {
  StatusBar sb;
  sb.wifi = wifiUp;
  sb.rssi = wifiUp ? WiFi.RSSI() : 0;
  struct tm t;
  if (getLocalTime(&t, 0)) strftime(sb.clock, sizeof(sb.clock), "%H:%M", &t);
  else strcpy(sb.clock, "--:--");
  switch (state) {
    case ST_LOCKDOWN: sb.mode = "LOCKDOWN"; break;
    case ST_ENROLL:   sb.mode = "ENROLEMENT"; break;
    default:          sb.mode = wifiUp ? "TRIPLELOCK" : "HORS LIGNE";
  }
  return sb;
}

static void updateScreen(uint32_t now) {
  bool on = state != ST_IDLE || present || (now - lastActivity < SCREEN_SLEEP_MS);
  dispSetPower(on);
  if (!on) return;
  if (!screenDirty && now - lastScreen < 1000) return;
  screenDirty = false;
  lastScreen = now;

  StatusBar sb = makeStatusBar();
  switch (state) {
    case ST_IDLE:
      dispScreen(sb, IC_SHIELD, DEVICE_NAME, present ? "Presentez" : "Pret",
                 present ? "votre badge" : "", false);
      break;
    case ST_WAIT_FINGER: {
      uint32_t left = (FINGER_TIMEOUT_MS - (now - stateSince)) / 1000;
      int prog = 100 - (int)((now - stateSince) * 100 / FINGER_TIMEOUT_MS);
      dispScreen(sb, IC_FINGER, "Bonjour", users[curUser].name,
                 "Doigt... " + String(left) + " s", false, false, prog);
      break;
    }
    case ST_GRANTED:
    case ST_DENIED:
      dispScreen(sb, resIcon, resTitle, resLine2, resLine3, resInvert);
      break;
    case ST_LOCKDOWN:
      if (manualLock) {
        dispScreen(sb, IC_LOCK, "VERROUILLE", "par l'admin", "", true);
      } else {
        int32_t rem = (int32_t)(lockUntil - now);
        dispScreen(sb, IC_LOCK, "LOCKDOWN", fmtDuration(rem > 0 ? rem / 1000 + 1 : 0),
                   "Trop d'echecs", true, true);
      }
      break;
    case ST_ENROLL: {
      Icon ic = en.step == EN_BADGE ? IC_CARD : (en.phase == 1 ? IC_WARN : IC_FINGER);
      const char* l2 = "Badge ?";
      if (en.step == EN_FINGER1) l2 = en.phase == 1 ? "Doigt contrainte" : "Posez le doigt";
      if (en.step == EN_LIFT)    l2 = "Retirez le doigt";
      if (en.step == EN_FINGER2) l2 = "Reposez-le";
      int total = en.withDuress ? 7 : 4;
      int step = (int)en.step + 1 + en.phase * 3;
      dispScreen(sb, ic, "Ajout " + en.name, l2, "", false, false, step * 100 / total);
      break;
    }
  }
}

static void pushStatus(uint32_t now) {
  if (webClientCount() == 0) return;
  if (!statusDirty && now - lastStatusPush < 1000) return;
  statusDirty = false;
  lastStatusPush = now;
  webBroadcast(appStatusJson());
}

// =====================================================================
//  Fonctions appelées par le serveur web (sous verrou)
// =====================================================================
bool appLock(uint32_t timeoutMs) {
  return xSemaphoreTake(appMutex, pdMS_TO_TICKS(timeoutMs)) == pdTRUE;
}

void appUnlock() { xSemaphoreGive(appMutex); }

String appStatusJson() {
  JsonDocument d;
  d["type"] = "status";
  d["state"] = stateName(state);
  d["present"] = present;
  JsonObject lk = d["lockdown"].to<JsonObject>();
  lk["active"] = lockActive;
  lk["manual"] = manualLock;
  int32_t rem = (int32_t)(lockUntil - millis());
  lk["remaining"] = (lockActive && !manualLock && rem > 0) ? rem / 1000 : 0;
  d["fails"] = fails;
  d["level"] = lockLevel;
  d["wifi"] = wifiUp;
  d["rssi"] = wifiUp ? WiFi.RSSI() : 0;
  d["ip"] = WiFi.localIP().toString();
  d["time"] = clockString();
  d["uptime"] = millis() / 1000;
  d["heap"] = ESP.getFreeHeap();
  d["users"] = userCount();
  d["fpOk"] = fpReady();
  d["rfidOk"] = rfidOk();
  d["oledOk"] = dispOk();
  d["version"] = FW_VERSION;
  char col[8];
  snprintf(col, sizeof(col), "#%06lX", (unsigned long)fbCurrentRGB());
  d["led"] = col;
  JsonObject e = d["enroll"].to<JsonObject>();
  e["active"] = en.active;
  e["step"] = en.active ? (int)en.step + 1 + en.phase * 3 : 0;
  e["steps"] = en.withDuress ? 7 : 4;
  e["msg"] = en.msg;
  String out;
  serializeJson(d, out);
  return out;
}

String appUsersJson() {
  JsonDocument d;
  JsonArray arr = d.to<JsonArray>();
  for (int i = 0; i < MAX_USERS; i++) {
    const User& u = users[i];
    if (!u.used) continue;
    JsonObject o = arr.add<JsonObject>();
    o["id"] = i;
    o["name"] = u.name;
    o["role"] = (int)u.role;
    o["uid"] = toHex(u.uid, u.uidLen);
    o["finger"] = u.fingerId;
    o["duress"] = u.duressId != 0;
    o["revoked"] = u.revoked;
    o["counter"] = u.counter;
  }
  String out;
  serializeJson(d, out);
  return out;
}

bool appStartEnroll(const String& name, Role role, bool withDuress, String& error) {
  if (en.active)                  { error = "Un enrolement est deja en cours"; return false; }
  if (lockActive)                 { error = "Impossible pendant un lockdown"; return false; }
  if (!fpReady())                 { error = "Capteur d'empreintes absent"; return false; }
  if (!rfidOk())                  { error = "Lecteur RFID absent"; return false; }
  if (findFreeUserSlot() < 0)     { error = "Nombre maximal d'utilisateurs atteint"; return false; }
  en = Enroll();
  en.active = true;
  en.name = name;
  en.role = role;
  en.withDuress = withDuress;
  setState(ST_ENROLL);
  enrollStep(EN_BADGE, "Presentez le nouveau badge sur le lecteur");
  return true;
}

void appCancelEnroll() {
  if (en.active) enrollFail("Annule par l'administrateur");
}

void appSetManualLockdown(bool on, const String& by) {
  if (on) {
    if (en.active) enrollFail("Lockdown active");
    manualLock = true;
    lockActive = true;
    persistSecurity();
    logEvent("LOCKDOWN", by, "Verrouillage manuel depuis l'interface web");
    setState(ST_LOCKDOWN);
  } else if (lockActive) {
    manualLock = false;
    lockActive = false;
    pendingLock = false;
    fails = 0;
    persistSecurity();
    logEvent("FIN_LOCKDOWN", by, "Leve depuis l'interface web");
    setState(ST_IDLE);
  }
}

bool appRevokeUser(int id, const String& by) {
  if (id < 0 || id >= MAX_USERS || !users[id].used) return false;
  users[id].revoked = true;
  saveUsers();
  logEvent("REVOCATION", users[id].name, "Badge revoque par " + by);
  statusDirty = true;
  return true;
}

bool appDeleteUser(int id, const String& by) {
  if (id < 0 || id >= MAX_USERS || !users[id].used) return false;
  if (state == ST_WAIT_FINGER && curUser == id) setState(ST_IDLE);
  String name = users[id].name;
  fpDelete(users[id].fingerId);
  if (users[id].duressId) fpDelete(users[id].duressId);
  memset(&users[id], 0, sizeof(User));
  saveUsers();
  logEvent("SUPPRESSION", name, "Utilisateur et empreintes supprimes par " + by);
  statusDirty = true;
  return true;
}

void appTestFeedback(const String& by) {
  fbPlay(SND_TEST);
  logEvent("TEST", by, "Test LED et buzzer");
}

// =====================================================================
//  setup / loop
// =====================================================================
static const char* resetReasonText() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON:  return "Mise sous tension";
    case ESP_RST_BROWNOUT: return "Chute de tension (brownout)";
    case ESP_RST_PANIC:    return "Plantage logiciel";
    case ESP_RST_SW:       return "Redemarrage logiciel";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:      return "Chien de garde";
    case ESP_RST_EXT:      return "Bouton EN";
    default:               return "Autre";
  }
}

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println(F("\n=== TripleLock " FW_VERSION " ==="));

  appMutex = xSemaphoreCreateMutex();
  pinMode(PIN_PIR, INPUT);

  storageBegin();
  fbBegin();
  fbPlay(SND_BOOT);

  bool oledOk = dispBegin();
  bool rfidReady = rfidBegin();
  bool fpOk = fpBegin();
  Serial.printf("OLED %s | RC522 %s | AS608 %s | %d utilisateur(s)\n",
                oledOk ? "OK" : "ABSENT", rfidReady ? "OK" : "ABSENT",
                fpOk ? "OK" : "ABSENT", userCount());

  // Compteurs de sécurité persistants
  fails      = prefGetU32("fails", 0);
  lockLevel  = prefGetU32("lockLvl", 0);
  lockActive = prefGetBool("lockAct", false);
  manualLock = prefGetBool("manLock", false);

  logEvent("DEMARRAGE", "", String(resetReasonText()) + " - v" FW_VERSION);
  if (!fpOk)      logEvent("CAPTEUR", "", "Capteur d'empreintes AS608 non detecte");
  if (!rfidReady) logEvent("CAPTEUR", "", "Lecteur RFID RC522 non detecte");

  WiFi.mode(WIFI_STA);
  WiFi.setHostname(HOSTNAME);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  configTzTime(TZ_INFO, "pool.ntp.org", "time.google.com");

  webBegin();

  // Un redémarrage pendant un lockdown ne le contourne pas : il reprend du début.
  if (lockActive) {
    if (manualLock) {
      logEvent("LOCKDOWN", "", "Redemarrage pendant un verrouillage manuel : verrouillage maintenu");
      setState(ST_LOCKDOWN);
    } else {
      uint32_t d = lockDurationFor(lockLevel > 0 ? lockLevel - 1 : 0);
      lockUntil = millis() + d * 1000UL;
      logEvent("LOCKDOWN", "", "Redemarrage pendant un lockdown : reprise pour " + String(d) + " s");
      setState(ST_LOCKDOWN);
    }
  } else {
    setState(ST_IDLE);
  }
  lastActivity = millis();
}

void loop() {
  if (appLock(50)) {
    uint32_t now = millis();
    updateWifi(now);
    updatePresence(now);

    switch (state) {
      case ST_IDLE:
        if (now - lastRfidPoll >= 100) {
          lastRfidPoll = now;
          if (rfidPoll()) handleBadge();
        }
        break;

      case ST_WAIT_FINGER:
        runWaitFinger(now);
        break;

      case ST_GRANTED:
      case ST_DENIED:
        if (now - stateSince >= resDuration) {
          if (pendingLock) { pendingLock = false; startLockdown(pendingLockReason); }
          else setState(ST_IDLE);
        }
        break;

      case ST_LOCKDOWN:
        if (!manualLock && (int32_t)(now - lockUntil) >= 0) {
          lockActive = false;
          persistSecurity();
          logEvent("FIN_LOCKDOWN", "", "Fin du verrouillage temporaire");
          setState(ST_IDLE);
          break;
        }
        // Les badges présentés pendant le lockdown sont ignorés mais journalisés
        if (now - lastRfidPoll >= 200) {
          lastRfidPoll = now;
          if (rfidPoll()) {
            String uid = rfidUidHex();
            rfidHalt();
            logEvent("TENTATIVE_LOCKDOWN", "", "Badge " + uid + " presente pendant le lockdown");
            fbPlay(SND_DENIED);
          }
        }
        // Présence prolongée pendant le lockdown : alarme
        if (present && !intrusionLogged && now - presenceStart > INTRUSION_AFTER_MS) {
          intrusionLogged = true;
          alarmUntil = now + ALARM_DURATION_MS;
          fbSetMode(FB_ALARM);
          logEvent("INTRUSION", "", "Presence prolongee pendant le lockdown");
        }
        if (alarmUntil && (int32_t)(now - alarmUntil) >= 0) {
          alarmUntil = 0;
          fbSetMode(FB_LOCKDOWN);
        }
        if (now - lastScreen >= 1000) screenDirty = true;   // décompte
        break;

      case ST_ENROLL:
        runEnroll(now);
        break;
    }

    fbUpdate();
    updateScreen(now);
    pushStatus(now);
    appUnlock();
  }
  webLoop();
  delay(5);
}
