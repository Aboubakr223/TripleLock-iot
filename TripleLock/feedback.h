#pragma once
#include <Arduino.h>

// Retour visuel (LED RGB) et sonore (buzzer passif), entièrement non bloquant.
enum FbMode : uint8_t {
  FB_OFF,
  FB_IDLE,        // bleu « respiration »
  FB_BADGE_OK,    // cyan clignotant : badge reconnu, en attente du doigt
  FB_GRANTED,     // vert fixe
  FB_DENIED,      // rouge, 3 flashs
  FB_CLONE,       // rouge / violet en alternance
  FB_LOCKDOWN,    // rouge fixe + bip toutes les 2 s
  FB_ENROLL,      // violet clignotant
  FB_ALARM        // rouge stroboscopique + sirène
};

enum Sound : uint8_t {
  SND_BADGE, SND_GRANTED, SND_DENIED, SND_CLONE, SND_STEP,
  SND_TICK, SND_BOOT, SND_TEST, SND_ERROR
};

void     fbBegin();
void     fbSetMode(FbMode m);
FbMode   fbGetMode();
void     fbPlay(Sound s);
void     fbSetOffline(bool offline);   // petit flash orange en veille si WiFi perdu
void     fbUpdate();                   // à appeler à chaque tour de loop()
uint32_t fbCurrentRGB();               // couleur actuelle, pour la LED virtuelle du site
