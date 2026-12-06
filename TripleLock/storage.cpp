#include "storage.h"
#include "crypto_utils.h"
#include <Preferences.h>
#include <LittleFS.h>
#include <ArduinoJson.h>
#include <vector>
#include <time.h>

User users[MAX_USERS];
const char* LOG_FILE = "/logs.txt";
static const char* LOG_OLD = "/logs.old.txt";
static const size_t LOG_MAX_BYTES = 48 * 1024;
static const char* LOG_HEADER = "date;uptime_s;evenement;utilisateur;detail";
static const uint32_t USERS_VERSION = 1;

static Preferences prefs;
static LogListener listener = nullptr;
static SemaphoreHandle_t logMutex = nullptr;

void storageBegin() {
  logMutex = xSemaphoreCreateMutex();
  prefs.begin("triplelock", false);
  if (!LittleFS.begin(true)) Serial.println(F("[FS] LittleFS indisponible"));

  memset(users, 0, sizeof(users));
  if (prefs.getUInt("usersVer", 0) == USERS_VERSION &&
      prefs.getBytesLength("users") == sizeof(users)) {
    prefs.getBytes("users", users, sizeof(users));
  }
}

bool saveUsers() {
  prefs.putUInt("usersVer", USERS_VERSION);
  return prefs.putBytes("users", users, sizeof(users)) == sizeof(users);
}

int findUserByUid(const uint8_t* uid, uint8_t len) {
  for (int i = 0; i < MAX_USERS; i++) {
    if (users[i].used && users[i].uidLen == len && memcmp(users[i].uid, uid, len) == 0) return i;
  }
  return -1;
}

int findFreeUserSlot() {
  for (int i = 0; i < MAX_USERS; i++) if (!users[i].used) return i;
  return -1;
}

uint16_t findFreeFingerSlot(uint16_t exclude) {
  for (uint16_t id = 1; id <= 127; id++) {
    if (id == exclude) continue;
    bool taken = false;
    for (int i = 0; i < MAX_USERS && !taken; i++) {
      if (users[i].used && (users[i].fingerId == id || users[i].duressId == id)) taken = true;
    }
    if (!taken) return id;
  }
  return 0;
}

int userCount() {
  int n = 0;
  for (int i = 0; i < MAX_USERS; i++) if (users[i].used) n++;
  return n;
}

const char* roleName(Role r) {
  switch (r) {
    case ROLE_ADMIN:    return "admin";
    case ROLE_RESIDENT: return "resident";
    case ROLE_GUEST:    return "invite";
  }
  return "?";
}

// ---------------------------------------------------------------- journal

void setLogListener(LogListener l) { listener = l; }

static String nowString() {
  struct tm t;
  if (!getLocalTime(&t, 0)) return "-";
  char buf[20];
  strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &t);
  return String(buf);
}

static void splitLine(const String& line, String f[5]) {
  int start = 0;
  for (int i = 0; i < 5; i++) {
    int p = (i < 4) ? line.indexOf(';', start) : -1;
    if (p < 0) {
      f[i] = line.substring(start);
      for (int j = i + 1; j < 5; j++) f[j] = "";
      return;
    }
    f[i] = line.substring(start, p);
    start = p + 1;
  }
}

static void fillEntry(JsonObject o, const String f[5]) {
  o["date"]   = f[0];
  o["up"]     = f[1].toInt();
  o["type"]   = f[2];
  o["who"]    = f[3];
  o["detail"] = f[4];
}

void logEvent(const char* type, const String& who, const String& detail) {
  String line = nowString() + ";" + String(millis() / 1000) + ";" + type + ";" +
                sanitizeText(who) + ";" + sanitizeText(detail);
  Serial.println("[LOG] " + line);

  if (logMutex && xSemaphoreTake(logMutex, pdMS_TO_TICKS(500)) == pdTRUE) {
    File f = LittleFS.open(LOG_FILE, FILE_APPEND);
    if (f && f.size() > LOG_MAX_BYTES) {
      f.close();
      LittleFS.remove(LOG_OLD);
      LittleFS.rename(LOG_FILE, LOG_OLD);
      f = LittleFS.open(LOG_FILE, FILE_APPEND);
    }
    if (f) {
      if (f.size() == 0) f.println(LOG_HEADER);
      f.println(line);
      f.close();
    }
    xSemaphoreGive(logMutex);
  }

  if (listener) {
    String fields[5];
    splitLine(line, fields);
    JsonDocument doc;
    doc["type"] = "log";
    fillEntry(doc["entry"].to<JsonObject>(), fields);
    String out;
    serializeJson(doc, out);
    listener(out);
  }
}

String logsAsJson(int maxEntries) {
  maxEntries = constrain(maxEntries, 1, 300);
  std::vector<String> ring;
  ring.reserve(maxEntries);
  size_t head = 0;

  if (logMutex && xSemaphoreTake(logMutex, pdMS_TO_TICKS(1000)) == pdTRUE) {
    File f = LittleFS.open(LOG_FILE, FILE_READ);
    if (f) {
      while (f.available()) {
        String line = f.readStringUntil('\n');
        line.trim();
        if (!line.length() || line.startsWith("date;")) continue;
        if ((int)ring.size() < maxEntries) ring.push_back(line);
        else { ring[head] = line; head = (head + 1) % maxEntries; }
      }
      f.close();
    }
    xSemaphoreGive(logMutex);
  }

  JsonDocument doc;
  JsonArray arr = doc.to<JsonArray>();
  size_t n = ring.size();
  for (size_t k = 0; k < n; k++) {            // du plus récent au plus ancien
    size_t idx = (head + n - 1 - k) % n;
    String fields[5];
    splitLine(ring[idx], fields);
    fillEntry(arr.add<JsonObject>(), fields);
  }
  String out;
  serializeJson(doc, out);
  return out;
}

// ---------------------------------------------------------------- préférences

uint32_t prefGetU32(const char* key, uint32_t def) { return prefs.getUInt(key, def); }
void     prefPutU32(const char* key, uint32_t v)   { prefs.putUInt(key, v); }
bool     prefGetBool(const char* key, bool def)    { return prefs.getBool(key, def); }
void     prefPutBool(const char* key, bool v)      { prefs.putBool(key, v); }

bool prefGetBytes(const char* key, void* buf, size_t len) {
  if (prefs.getBytesLength(key) != len) return false;
  return prefs.getBytes(key, buf, len) == len;
}

void prefPutBytes(const char* key, const void* buf, size_t len) {
  prefs.putBytes(key, buf, len);
}
