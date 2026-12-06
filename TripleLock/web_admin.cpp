#include "web_admin.h"
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <LittleFS.h>
#include <ArduinoJson.h>
#include "triplelock_config.h"
#include "secrets.h"
#include "crypto_utils.h"
#include "storage.h"
#include "app_api.h"
#include "web_ui.h"

static AsyncWebServer server(80);
static AsyncWebSocket ws("/ws");

// ---------------------------------------------------------------- comptes et sessions

struct Session    { char token[33]; uint32_t expires; bool used; };
struct LoginGuard { uint32_t ip; uint8_t fails; uint32_t blockedUntil; uint32_t lastSeen; };

static Session    sessions[MAX_SESSIONS];
static LoginGuard guards[8];

static char    adminUser[24];
static uint8_t adminSalt[16];
static uint8_t adminHash[32];
static bool    mustChange = true;

// Hachage salé et itéré : ralentit fortement une attaque hors ligne
// si le contenu de la mémoire flash était extrait.
static void hashPassword(const String& pass, const uint8_t salt[16], uint8_t out[32]) {
  uint8_t buf[16 + 64];
  size_t plen = pass.length() > 64 ? 64 : pass.length();
  memcpy(buf, salt, 16);
  memcpy(buf + 16, pass.c_str(), plen);
  sha256(buf, 16 + plen, out);
  uint8_t round[32 + 16];
  for (int i = 1; i < PASSWORD_ROUNDS; i++) {
    memcpy(round, out, 32);
    memcpy(round + 32, salt, 16);
    sha256(round, sizeof(round), out);
  }
  memset(buf, 0, sizeof(buf));
}

static void loadAdmin() {
  strlcpy(adminUser, ADMIN_DEFAULT_USER, sizeof(adminUser));
  if (!prefGetBytes("admSalt", adminSalt, 16) || !prefGetBytes("admHash", adminHash, 32)) {
    randomBytes(adminSalt, 16);
    hashPassword(ADMIN_DEFAULT_PASSWORD, adminSalt, adminHash);
    prefPutBytes("admSalt", adminSalt, 16);
    prefPutBytes("admHash", adminHash, 32);
    prefPutBool("admMust", true);
  }
  mustChange = prefGetBool("admMust", true);
}

static bool before(uint32_t deadline) { return (int32_t)(deadline - millis()) > 0; }

static String cookieToken(AsyncWebServerRequest* r) {
  const AsyncWebHeader* h = r->getHeader("Cookie");
  if (!h) return "";
  const String& c = h->value();
  int i = c.indexOf("sid=");
  if (i < 0) return "";
  String t = c.substring(i + 4, i + 4 + 32);
  return t.length() == 32 ? t : "";
}

static Session* findSession(AsyncWebServerRequest* r) {
  String t = cookieToken(r);
  if (!t.length()) return nullptr;
  for (auto& s : sessions) {
    if (s.used && before(s.expires) &&
        constTimeEq((const uint8_t*)s.token, (const uint8_t*)t.c_str(), 32)) return &s;
  }
  return nullptr;
}

static bool isAuthed(AsyncWebServerRequest* r) {
  Session* s = findSession(r);
  if (!s) return false;
  s->expires = millis() + SESSION_TTL_MS;    // expiration glissante
  return true;
}

static String newSession() {
  Session* slot = nullptr;
  for (auto& s : sessions) if (!s.used || !before(s.expires)) { slot = &s; break; }
  if (!slot) {                                // toutes occupées : on remplace la plus ancienne
    slot = &sessions[0];
    for (auto& s : sessions) if ((int32_t)(s.expires - slot->expires) < 0) slot = &s;
  }
  uint8_t raw[16];
  randomBytes(raw, sizeof(raw));
  String hex = toHex(raw, sizeof(raw));
  strlcpy(slot->token, hex.c_str(), sizeof(slot->token));
  slot->expires = millis() + SESSION_TTL_MS;
  slot->used = true;
  return hex;
}

static void dropAllSessions() {
  for (auto& s : sessions) s.used = false;
}

static LoginGuard* guardFor(uint32_t ip) {
  LoginGuard* oldest = &guards[0];
  for (auto& g : guards) {
    if (g.ip == ip) { g.lastSeen = millis(); return &g; }
    if ((int32_t)(g.lastSeen - oldest->lastSeen) < 0) oldest = &g;
  }
  *oldest = LoginGuard{ip, 0, 0, (uint32_t)millis()};
  return oldest;
}

// ---------------------------------------------------------------- réponses

static void addSecurityHeaders(AsyncWebServerResponse* res) {
  res->addHeader("Cache-Control", "no-store");
  res->addHeader("X-Content-Type-Options", "nosniff");
  res->addHeader("X-Frame-Options", "DENY");
  res->addHeader("Referrer-Policy", "no-referrer");
}

static void sendJson(AsyncWebServerRequest* r, int code, const String& body) {
  AsyncWebServerResponse* res = r->beginResponse(code, "application/json", body);
  addSecurityHeaders(res);
  r->send(res);
}

static void sendError(AsyncWebServerRequest* r, int code, const String& msg) {
  JsonDocument d;
  d["ok"] = false;
  d["error"] = msg;
  String out;
  serializeJson(d, out);
  sendJson(r, code, out);
}

static void sendOk(AsyncWebServerRequest* r) { sendJson(r, 200, "{\"ok\":true}"); }

static String param(AsyncWebServerRequest* r, const char* name) {
  if (r->hasParam(name, true)) return r->getParam(name, true)->value();
  return "";
}

// Toute requête de l'interface envoie l'en-tête X-TripleLock. Un autre site ne peut pas
// l'ajouter sans autorisation CORS : c'est la protection anti-CSRF (avec SameSite=Strict).
static bool requireAuth(AsyncWebServerRequest* r, bool isPost) {
  if (isPost && !r->hasHeader("X-TripleLock")) { sendError(r, 403, "Requete refusee"); return false; }
  if (!isAuthed(r)) { sendError(r, 401, "Session expiree"); return false; }
  return true;
}

static String ipOf(AsyncWebServerRequest* r) { return r->client()->remoteIP().toString(); }

// Exécute une action sur l'état de l'application sous verrou
template <typename F>
static void withApp(AsyncWebServerRequest* r, F fn) {
  if (!appLock()) { sendError(r, 503, "Terminal occupe, reessayez"); return; }
  fn();
  appUnlock();
}

// ---------------------------------------------------------------- WebSocket

// Le WebSocket ne sert qu'à pousser des messages vers le navigateur. On ne prend pas
// le verrou de l'application ici (risque d'interblocage avec loop() qui diffuse) :
// loop() envoie l'état à tous les clients connectés au plus tard 1 s après.
static void onWsEvent(AsyncWebSocket* server, AsyncWebSocketClient* client, AwsEventType type,
                      void* arg, uint8_t* data, size_t len) {
  if (type == WS_EVT_CONNECT) Serial.printf("[WS] client %u connecte\n", client->id());
}

void webBroadcast(const String& msg) {
  if (ws.count() > 0) ws.textAll(msg);
}

int webClientCount() { return ws.count(); }

void webLoop() {
  static uint32_t last = 0;
  if (millis() - last > 2000) {
    last = millis();
    ws.cleanupClients();
  }
}

// ---------------------------------------------------------------- routes

void webBegin() {
  loadAdmin();
  setLogListener(webBroadcast);

  // Seule une session valide peut ouvrir le WebSocket
  ws.setFilter([](AsyncWebServerRequest* r) { return isAuthed(r); });
  ws.onEvent(onWsEvent);
  server.addHandler(&ws);

  server.on("/", HTTP_GET, [](AsyncWebServerRequest* r) {
    AsyncWebServerResponse* res = r->beginResponse(200, "text/html", INDEX_HTML);
    addSecurityHeaders(res);
    res->addHeader("Content-Security-Policy",
                   "default-src 'self'; script-src 'self' 'unsafe-inline'; style-src 'self' 'unsafe-inline'; "
                   "connect-src 'self' ws: wss:; img-src 'self' data:; frame-ancestors 'none'");
    r->send(res);
  });

  // ----- authentification -----
  server.on("/api/login", HTTP_POST, [](AsyncWebServerRequest* r) {
    if (!r->hasHeader("X-TripleLock")) { sendError(r, 403, "Requete refusee"); return; }
    uint32_t ip = r->client()->remoteIP();
    LoginGuard* g = guardFor(ip);
    if (g->blockedUntil && before(g->blockedUntil)) {
      uint32_t left = (g->blockedUntil - millis()) / 1000 + 1;
      sendError(r, 429, "Trop d'essais. Reessayez dans " + String(left) + " s");
      return;
    }
    String user = param(r, "user");
    String pass = param(r, "pass");
    uint8_t h[32];
    hashPassword(pass, adminSalt, h);
    bool okPass = constTimeEq(h, adminHash, 32);
    bool okUser = user.equals(adminUser);

    if (!(okPass && okUser)) {
      g->fails++;
      logEvent("LOGIN_ECHEC", user.substring(0, 20), "IP " + ipOf(r));
      if (g->fails >= LOGIN_MAX_FAILS) {
        g->fails = 0;
        g->blockedUntil = millis() + LOGIN_BLOCK_MS;
        logEvent("LOGIN_BLOQUE", "", "IP " + ipOf(r) + " bloquee " + String(LOGIN_BLOCK_MS / 60000) + " min");
      }
      sendError(r, 401, "Identifiant ou mot de passe incorrect");
      return;
    }

    g->fails = 0;
    g->blockedUntil = 0;
    String token = newSession();
    logEvent("LOGIN_OK", adminUser, "IP " + ipOf(r));
    String body = String("{\"ok\":true,\"mustChange\":") + (mustChange ? "true" : "false") + "}";
    AsyncWebServerResponse* res = r->beginResponse(200, "application/json", body);
    addSecurityHeaders(res);
    res->addHeader("Set-Cookie", "sid=" + token + "; Path=/; HttpOnly; SameSite=Strict; Max-Age=" +
                                 String(SESSION_TTL_MS / 1000));
    r->send(res);
  });

  server.on("/api/logout", HTTP_POST, [](AsyncWebServerRequest* r) {
    Session* s = findSession(r);
    if (s) s->used = false;
    AsyncWebServerResponse* res = r->beginResponse(200, "application/json", "{\"ok\":true}");
    addSecurityHeaders(res);
    res->addHeader("Set-Cookie", "sid=; Path=/; HttpOnly; SameSite=Strict; Max-Age=0");
    r->send(res);
  });

  server.on("/api/me", HTTP_GET, [](AsyncWebServerRequest* r) {
    if (!requireAuth(r, false)) return;
    String body = String("{\"ok\":true,\"user\":\"") + adminUser + "\",\"mustChange\":" +
                  (mustChange ? "true" : "false") + "}";
    sendJson(r, 200, body);
  });

  server.on("/api/password", HTTP_POST, [](AsyncWebServerRequest* r) {
    if (!requireAuth(r, true)) return;
    String oldp = param(r, "old"), newp = param(r, "new");
    uint8_t h[32];
    hashPassword(oldp, adminSalt, h);
    if (!constTimeEq(h, adminHash, 32)) { sendError(r, 400, "Mot de passe actuel incorrect"); return; }
    if (newp.length() < PASSWORD_MIN_LEN || newp.length() > 64) {
      sendError(r, 400, "Le nouveau mot de passe doit faire entre " + String(PASSWORD_MIN_LEN) + " et 64 caracteres");
      return;
    }
    if (newp == ADMIN_DEFAULT_PASSWORD) { sendError(r, 400, "Choisissez un mot de passe different de celui par defaut"); return; }
    randomBytes(adminSalt, 16);
    hashPassword(newp, adminSalt, adminHash);
    prefPutBytes("admSalt", adminSalt, 16);
    prefPutBytes("admHash", adminHash, 32);
    prefPutBool("admMust", false);
    mustChange = false;
    // Les autres sessions sont fermées ; on garde celle de la requête
    Session* keep = findSession(r);
    for (auto& s : sessions) if (&s != keep) s.used = false;
    logEvent("MOT_DE_PASSE", adminUser, "Mot de passe administrateur modifie");
    sendOk(r);
  });

  // ----- état et utilisateurs -----
  server.on("/api/status", HTTP_GET, [](AsyncWebServerRequest* r) {
    if (!requireAuth(r, false)) return;
    withApp(r, [&]() { sendJson(r, 200, appStatusJson()); });
  });

  // Les routes les plus précises sont déclarées avant leurs préfixes
  server.on("/api/users/revoke", HTTP_POST, [](AsyncWebServerRequest* r) {
    if (!requireAuth(r, true)) return;
    int id = param(r, "id").toInt();
    withApp(r, [&]() {
      if (appRevokeUser(id, adminUser)) sendOk(r);
      else sendError(r, 404, "Utilisateur introuvable");
    });
  });

  server.on("/api/users/delete", HTTP_POST, [](AsyncWebServerRequest* r) {
    if (!requireAuth(r, true)) return;
    int id = param(r, "id").toInt();
    withApp(r, [&]() {
      if (appDeleteUser(id, adminUser)) sendOk(r);
      else sendError(r, 404, "Utilisateur introuvable");
    });
  });

  server.on("/api/users", HTTP_GET, [](AsyncWebServerRequest* r) {
    if (!requireAuth(r, false)) return;
    withApp(r, [&]() { sendJson(r, 200, appUsersJson()); });
  });

  server.on("/api/enroll/cancel", HTTP_POST, [](AsyncWebServerRequest* r) {
    if (!requireAuth(r, true)) return;
    withApp(r, [&]() { appCancelEnroll(); sendOk(r); });
  });

  server.on("/api/enroll", HTTP_POST, [](AsyncWebServerRequest* r) {
    if (!requireAuth(r, true)) return;
    String raw = param(r, "name");
    if (raw.length() > 20) { sendError(r, 400, "Nom trop long (20 caracteres max)"); return; }
    String name = sanitizeText(raw);
    if (!name.length()) { sendError(r, 400, "Nom invalide"); return; }
    int role = param(r, "role").toInt();
    if (role < 0 || role > 2) role = ROLE_RESIDENT;
    bool duress = param(r, "duress") == "1";
    withApp(r, [&]() {
      String err;
      if (appStartEnroll(name, (Role)role, duress, err)) sendOk(r);
      else sendError(r, 409, err);
    });
  });

  // ----- commandes -----
  server.on("/api/lockdown", HTTP_POST, [](AsyncWebServerRequest* r) {
    if (!requireAuth(r, true)) return;
    bool on = param(r, "on") == "1";
    withApp(r, [&]() { appSetManualLockdown(on, adminUser); sendOk(r); });
  });

  server.on("/api/test", HTTP_POST, [](AsyncWebServerRequest* r) {
    if (!requireAuth(r, true)) return;
    withApp(r, [&]() { appTestFeedback(adminUser); sendOk(r); });
  });

  // ----- journal -----
  server.on("/api/logs.csv", HTTP_GET, [](AsyncWebServerRequest* r) {
    if (!requireAuth(r, false)) return;
    if (!LittleFS.exists(LOG_FILE)) { sendError(r, 404, "Journal vide"); return; }
    AsyncWebServerResponse* res = r->beginResponse(LittleFS, LOG_FILE, "text/csv", true);
    addSecurityHeaders(res);
    r->send(res);
  });

  server.on("/api/logs", HTTP_GET, [](AsyncWebServerRequest* r) {
    if (!requireAuth(r, false)) return;
    int limit = r->hasParam("limit") ? r->getParam("limit")->value().toInt() : 200;
    sendJson(r, 200, logsAsJson(limit));
  });

  server.onNotFound([](AsyncWebServerRequest* r) { sendError(r, 404, "Introuvable"); });
  server.begin();
}
