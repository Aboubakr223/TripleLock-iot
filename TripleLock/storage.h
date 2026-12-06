#pragma once
#include <Arduino.h>
#include "triplelock_config.h"

enum Role : uint8_t { ROLE_ADMIN = 0, ROLE_RESIDENT = 1, ROLE_GUEST = 2 };

struct User {
  bool     used;
  bool     revoked;
  Role     role;
  uint8_t  uidLen;
  uint8_t  uid[10];
  char     name[24];
  uint8_t  secretHash[32];   // SHA-256 du secret écrit sur le badge (jamais le secret lui-même)
  uint32_t counter;          // compteur de passages attendu sur le badge
  uint16_t fingerId;         // numéro de l'empreinte dans l'AS608
  uint16_t duressId;         // empreinte de contrainte, 0 si aucune
};

extern User users[MAX_USERS];

void        storageBegin();
bool        saveUsers();
int         findUserByUid(const uint8_t* uid, uint8_t len);
int         findFreeUserSlot();
uint16_t    findFreeFingerSlot(uint16_t exclude = 0);
int         userCount();
const char* roleName(Role r);

// ----- Journal d'audit -----
// Fichier CSV /logs.txt (séparateur ;) : date;uptime_s;evenement;utilisateur;detail
// Rotation à 48 Ko vers /logs.old.txt.
typedef void (*LogListener)(const String& json);
void   setLogListener(LogListener listener);
void   logEvent(const char* type, const String& who, const String& detail);
String logsAsJson(int maxEntries);
extern const char* LOG_FILE;

// ----- Petites valeurs persistantes (NVS) -----
uint32_t prefGetU32(const char* key, uint32_t def);
void     prefPutU32(const char* key, uint32_t v);
bool     prefGetBool(const char* key, bool def);
void     prefPutBool(const char* key, bool v);
bool     prefGetBytes(const char* key, void* buf, size_t len);
void     prefPutBytes(const char* key, const void* buf, size_t len);
