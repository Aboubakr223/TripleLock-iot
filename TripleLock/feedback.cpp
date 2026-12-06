#include "feedback.h"
#include "triplelock_config.h"
#include <math.h>

struct Note { uint16_t freq; uint16_t ms; };   // freq 0 = silence

static const Note S_BADGE[]   = {{2000, 60}};
static const Note S_GRANTED[] = {{1500, 80}, {0, 40}, {2200, 140}};
static const Note S_DENIED[]  = {{330, 500}};
static const Note S_CLONE[]   = {{950, 150}, {620, 150}, {950, 150}, {620, 150}, {950, 150}, {620, 150}};
static const Note S_STEP[]    = {{1800, 60}};
static const Note S_TICK[]    = {{1000, 40}};
static const Note S_BOOT[]    = {{1200, 70}, {0, 30}, {1600, 70}, {0, 30}, {2000, 90}};
static const Note S_TEST[]    = {{800, 120}, {1200, 120}, {1600, 120}, {2000, 160}};
static const Note S_ERROR[]   = {{500, 120}, {0, 60}, {500, 120}};

static const Note* snd = nullptr;
static uint8_t  sndLen = 0, sndIdx = 0;
static uint32_t sndNext = 0;

static FbMode   mode = FB_OFF;
static uint32_t modeSince = 0, lastTick = 0;
static bool     offline = false;
static uint8_t  curR = 0, curG = 0, curB = 0;

static void writeRGB(uint8_t r, uint8_t g, uint8_t b) {
  curR = r; curG = g; curB = b;
#if LED_COMMON_ANODE
  r = 255 - r; g = 255 - g; b = 255 - b;
#endif
  ledcWrite(PIN_LED_R, r);
  ledcWrite(PIN_LED_G, g);
  ledcWrite(PIN_LED_B, b);
}

void fbBegin() {
  // API LEDC du core ESP32 3.x. Les canaux sont choisis à la main : deux canaux
  // voisins partagent le même timer, et le buzzer change sans cesse de fréquence.
  // R et G sur le timer 0, B seul sur le timer 1, buzzer seul sur le timer 2.
  ledcAttachChannel(PIN_LED_R, 5000, 8, 0);
  ledcAttachChannel(PIN_LED_G, 5000, 8, 1);
  ledcAttachChannel(PIN_LED_B, 5000, 8, 2);
  ledcAttachChannel(PIN_BUZZER, 2000, 10, 4);
  ledcWriteTone(PIN_BUZZER, 0);
  writeRGB(0, 0, 0);
}

#define LOAD(arr) do { snd = arr; sndLen = sizeof(arr) / sizeof(arr[0]); } while (0)

void fbPlay(Sound s) {
  switch (s) {
    case SND_BADGE:   LOAD(S_BADGE);   break;
    case SND_GRANTED: LOAD(S_GRANTED); break;
    case SND_DENIED:  LOAD(S_DENIED);  break;
    case SND_CLONE:   LOAD(S_CLONE);   break;
    case SND_STEP:    LOAD(S_STEP);    break;
    case SND_TICK:    LOAD(S_TICK);    break;
    case SND_BOOT:    LOAD(S_BOOT);    break;
    case SND_TEST:    LOAD(S_TEST);    break;
    case SND_ERROR:   LOAD(S_ERROR);   break;
  }
  sndIdx = 0;
  sndNext = millis();
}

void fbSetMode(FbMode m) {
  mode = m;
  modeSince = millis();
}

FbMode fbGetMode() { return mode; }
void fbSetOffline(bool off) { offline = off; }

static void soundUpdate(uint32_t now) {
  if (!snd) return;
  if ((int32_t)(now - sndNext) < 0) return;
  if (sndIdx >= sndLen) {
    ledcWriteTone(PIN_BUZZER, 0);
    snd = nullptr;
    return;
  }
  const Note& n = snd[sndIdx++];
  ledcWriteTone(PIN_BUZZER, n.freq);
  sndNext = now + n.ms;
}

void fbUpdate() {
  uint32_t now = millis();
  uint32_t t = now - modeSince;

  // Couleurs pleines et constantes, sans clignotement :
  //   attente d'authentification -> bleu, échec -> rouge, succès -> vert.
  // Les sons (bips, sirène) restent pour distinguer les situations.
  (void)t;
  switch (mode) {
    case FB_IDLE:        // en attente d'un badge
    case FB_BADGE_OK:    // badge accepté, en attente du doigt
      writeRGB(0, 0, 255);
      break;
    case FB_GRANTED:     // authentification réussie
      writeRGB(0, 255, 0);
      break;
    case FB_DENIED:      // authentification refusée
    case FB_CLONE:       // badge cloné
    case FB_LOCKDOWN:    // verrouillage après trop d'échecs
    case FB_ALARM:       // intrusion pendant le verrouillage
      writeRGB(255, 0, 0);
      if (mode == FB_LOCKDOWN && now - lastTick >= 2000) { lastTick = now; if (!snd) fbPlay(SND_TICK); }
      if (mode == FB_ALARM && !snd) fbPlay(SND_CLONE);
      break;
    case FB_ENROLL:      // ajout d'un utilisateur depuis l'interface web
      writeRGB(160, 0, 255);
      break;
    default:
      writeRGB(0, 0, 0);
  }
  soundUpdate(now);
}

uint32_t fbCurrentRGB() {
  return ((uint32_t)curR << 16) | ((uint32_t)curG << 8) | curB;
}
