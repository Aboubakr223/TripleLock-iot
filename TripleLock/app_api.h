#pragma once
#include <Arduino.h>
#include "storage.h"

// Interface entre le serveur web (tâche réseau) et la logique principale (loop).
// Toute fonction ci-dessous doit être appelée entre appLock() et appUnlock().
bool   appLock(uint32_t timeoutMs = 1500);
void   appUnlock();

String appStatusJson();
String appUsersJson();
bool   appStartEnroll(const String& name, Role role, bool withDuress, String& error);
void   appCancelEnroll();
void   appSetManualLockdown(bool on, const String& by);
bool   appRevokeUser(int id, const String& by);
bool   appDeleteUser(int id, const String& by);
void   appTestFeedback(const String& by);
