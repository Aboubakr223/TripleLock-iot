#pragma once
#include <Arduino.h>

// Écrans de l'OLED 128x64 : barre d'état en haut (heure, mode, WiFi),
// une icône 32x32 à gauche et jusqu'à trois lignes de texte à droite.
enum Icon : uint8_t {
  IC_NONE, IC_SHIELD, IC_FINGER, IC_CHECK, IC_CROSS, IC_WARN, IC_LOCK, IC_CARD, IC_ENROLL
};

struct StatusBar {
  bool wifi;
  int  rssi;
  char clock[6];      // "HH:MM" ou "--:--"
  const char* mode;   // texte centré : "VEILLE", "LOCKDOWN"...
};

bool dispBegin();
bool dispOk();
void dispSetPower(bool on);

// title, line2, line3 : texte ASCII (les accents sont convertis automatiquement)
// invertTitle : titre en blanc sur fond noir inversé (alertes)
// bigLine2    : ligne 2 en grande taille (décompte du lockdown)
// progress    : 0-100 pour afficher une barre, -1 pour aucune
void dispScreen(const StatusBar& sb, Icon icon, const String& title,
                const String& line2, const String& line3,
                bool invertTitle = false, bool bigLine2 = false, int progress = -1);

String asciiFold(const String& in);
