#pragma once
// =====================================================================
//  TripleLock — configuration matérielle et comportementale
//  Les secrets (WiFi, mot de passe, clé maître des badges) sont dans
//  secrets.h, qui n'est jamais commité.
// =====================================================================

// ----- Identité -----
#define DEVICE_NAME   "TripleLock"
#define HOSTNAME      "triplelock"                       // http://triplelock.local
#define FW_VERSION    "1.0.0"
#define TZ_INFO       "CET-1CEST,M3.5.0,M10.5.0/3"    // heure de Paris (été/hiver)

// ----- Broches (voir la page de câblage) -----
#define PIN_PIR        35   // entrée seule, sortie 3,3 V du HC-SR501
#define PIN_LED_R      32
#define PIN_LED_G      25
#define PIN_LED_B      26
#define PIN_BUZZER     13   // buzzer passif via 100 ohms

#define PIN_SPI_SCK    18   // RC522
#define PIN_SPI_MISO   19
#define PIN_SPI_MOSI   23
#define PIN_RC522_SS    5
#define PIN_RC522_RST   4

#define PIN_I2C_SDA    21   // OLED SSD1306
#define PIN_I2C_SCL    22
#define OLED_ADDR      0x3C

#define PIN_FP_RX      16   // RX2 de l'ESP32  <- TX de l'AS608
#define PIN_FP_TX      17   // TX2 de l'ESP32  -> RX de l'AS608
#define FP_BAUD        57600

#define LED_COMMON_ANODE 0  // 1 = LED RGB à anode commune (patte longue sur 3V3), 0 = cathode commune (patte longue sur GND)

// ----- Contrôle d'accès -----
#define MAX_USERS               20
#define FINGER_TIMEOUT_MS       10000UL   // délai pour poser le doigt après le badge
#define RESULT_SCREEN_MS        2500UL    // durée d'affichage autorisé / refusé
#define CLONE_SCREEN_MS         5000UL
#define FP_MIN_CONFIDENCE       50        // score minimal de correspondance AS608

// ----- Anti force brute -----
#define MAX_FAILS_BEFORE_LOCK   3
#define LOCKDOWN_BASE_S         30UL      // 30 s, puis 60, 120... (doublé à chaque lockdown)
#define LOCKDOWN_MAX_S          900UL     // plafond : 15 min

// ----- Présence (PIR) -----
#define PIR_WARMUP_MS           30000UL   // le HC-SR501 se stabilise après l'allumage
#define PIR_HOLD_MS             5000UL    // présence maintenue après le dernier mouvement
#define LOITER_ALERT_S          60UL      // alerte si présence sans authentification
#define INTRUSION_AFTER_MS      10000UL   // présence prolongée pendant un lockdown
#define ALARM_DURATION_MS       10000UL
#define SCREEN_SLEEP_MS         30000UL   // OLED éteint sans activité

// ----- Enrôlement -----
#define ENROLL_STEP_TIMEOUT_MS  30000UL

// ----- Interface web -----
#define SESSION_TTL_MS     (30UL * 60UL * 1000UL)   // 30 min d'inactivité
#define MAX_SESSIONS       4
#define LOGIN_MAX_FAILS    5
#define LOGIN_BLOCK_MS     (5UL * 60UL * 1000UL)    // IP bloquée 5 min
#define PASSWORD_ROUNDS    5000                     // itérations de hachage
#define PASSWORD_MIN_LEN   10
