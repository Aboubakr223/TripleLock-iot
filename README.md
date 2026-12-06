# TripleLock

**Terminal de contrôle d'accès IoT à triple authentification (badge RFID + code PIN + empreinte digitale) sur ESP32, conçu « sécurité d'abord ».**

> État actuel : le badge et l'empreinte sont opérationnels. Le code PIN (clavier tactile TTP229) et la photo de preuve (ESP32-CAM) sont câblés et en cours d'intégration.

TripleLock vérifie un badge MIFARE puis l'empreinte de son propriétaire. Il détecte les badges clonés, résiste à la force brute, alerte en cas de contrainte ou de présence suspecte, et s'administre depuis une interface web temps réel servie par l'ESP32 lui-même.

---

## Fonctionnalités

| Domaine | Ce que fait TripleLock |
|---|---|
| Authentification | Badge RFID (ce que l'on possède) **puis** empreinte (ce que l'on est). L'empreinte doit appartenir au propriétaire du badge. |
| Anti-clonage RFID | Clé MIFARE différente pour chaque badge (HMAC-SHA256 de l'UID), secret aléatoire sur le badge, compteur de passages anti-rejeu. |
| Anti force brute | Après 3 échecs : lockdown de 30 s, puis 60 s, 120 s… (15 min max). Les compteurs survivent à un redémarrage. |
| Contrainte | Un « doigt de contrainte » ouvre normalement mais envoie une alerte silencieuse à l'administrateur. |
| Présence (PIR) | Réveil de l'écran, alerte « présence suspecte » après 60 s sans authentification, alarme si présence prolongée pendant un lockdown. |
| Retour utilisateur | Écran OLED (icônes, décompte), LED RGB et buzzer avec un code couleur et sonore par état. |
| Administration web | Tableau de bord temps réel (WebSocket), enrôlement guidé, révocation, journal filtrable, export CSV, verrouillage à distance. |
| Traçabilité | Journal d'audit horodaté (NTP) dans la mémoire flash, avec rotation. |
| Résilience | Sans WiFi, l'authentification locale continue (mode dégradé) ; la cause de chaque redémarrage est journalisée. |

---

## Matériel

| Composant | Rôle |
|---|---|
| ESP32 DevKit V1 (30 broches) | Microcontrôleur, WiFi |
| AS608 | Capteur d'empreintes (UART) |
| RC522 + badges MIFARE Classic 1K | Lecteur RFID (SPI) |
| OLED SSD1306 0,96" I2C | Écran |
| HC-SR501 | Détecteur de présence |
| LED RGB cathode commune + 3 × 100 Ω | Voyant d'état |
| Buzzer passif + 100 Ω | Sons |
| Module d'alimentation MB102 | 9 V → 5 V, bouton ON/OFF général |
| Batterie Li-ion 9 V rechargeable + clip vers jack 5,5 × 2,1 | Alimentation autonome |
| 2 breadboards, fils | Montage |

**Alimentation :** la batterie 9 V se branche sur le jack du MB102, qui fournit le 5 V au rail gauche, puis à l'ESP32 par `VIN`. L'ESP32 produit le 3,3 V des modules. Consommation : environ 150 à 250 mA, soit 3 à 5 h d'autonomie avec une batterie de 600 à 1 000 mAh.

⚠️ Ne jamais allumer le MB102 et brancher l'USB de l'ESP32 en même temps : pour programmer, MB102 sur OFF.

### Brochage

| Module | Broche module | ESP32 |
|---|---|---|
| AS608 | TX / RX | GPIO16 (RX2) / GPIO17 (TX2) |
| AS608 | Vi, GND | 3V3, GND |
| RC522 | SDA (SS), SCK, MOSI, MISO, RST | GPIO5, 18, 23, 19, 4 |
| RC522 | 3.3V, GND | 3V3, GND (**jamais 5 V**) |
| OLED | SDA, SCL | GPIO21, GPIO22 |
| OLED | VCC, GND | 3V3, GND |
| PIR | OUT | GPIO35 |
| PIR | VCC, GND | VIN (5 V), GND |
| LED RGB | R, G, B (via 100 Ω) | GPIO32, 25, 26 |
| LED RGB | Patte longue (commune) | GND |
| MB102 | +5V, GND | VIN (rail gauche), GND |
| Buzzer | + (via 100 Ω) | GPIO13 |

Le schéma breadboard complet et le schéma électrique sont dans le dossier `docs/` (à ajouter : capture de la page de câblage).

---

## Installation

### 1. Arduino IDE et carte ESP32
1. Installe **Arduino IDE 2**.
2. Gestionnaire de cartes : installe **esp32 by Espressif Systems**, version **3.0 ou plus récente** (testé en compilation avec la 4.0.0).
3. Carte : **ESP32 Dev Module**.
4. Menu *Outils → Partition Scheme* : choisis **Huge APP (3MB No OTA/1MB SPIFFS)**. Avec le schéma par défaut, le firmware occupe 96 % de la place disponible ; « Huge APP » laisse de la marge et garde 1 Mo pour le journal (LittleFS).

### 2. Bibliothèques (Gestionnaire de bibliothèques)
| Bibliothèque | Auteur |
|---|---|
| Adafruit Fingerprint Sensor Library | Adafruit |
| MFRC522 | GithubCommunity (miguelbalboa) |
| Adafruit SSD1306 | Adafruit (installe aussi Adafruit GFX) |
| ArduinoJson (v7) | Benoit Blanchon |
| ESP Async WebServer | ESP32Async |
| Async TCP | ESP32Async |

`Preferences`, `LittleFS`, `WiFi`, `ESPmDNS` et mbedTLS sont fournis avec la carte ESP32.

### 3. Secrets
```
cp secrets.example.h secrets.h
```
Remplis le WiFi, le mot de passe admin initial et une **longue chaîne aléatoire** pour `CARD_MASTER_SECRET`. Ne change plus cette clé ensuite : les badges enrôlés ne s'ouvriraient plus. `secrets.h` est ignoré par Git.

### 4. Téléversement
Ouvre `TripleLock.ino`, téléverse, puis ouvre le moniteur série à **115200 bauds**. Tu dois voir l'état des trois capteurs et l'adresse IP.

---

## Utilisation

1. Ouvre **http://triplelock.local** (ou l'adresse IP affichée) depuis un appareil du même réseau.
2. Connecte-toi avec les identifiants de `secrets.h`. **Le changement du mot de passe est demandé immédiatement.**
3. Onglet **Utilisateurs** : saisis un nom, choisis le rôle, coche « Doigt de contrainte » si besoin, puis suis les étapes à l'écran et sur l'OLED :
   badge → doigt → retirer → reposer (→ doigt de contrainte).
4. Au terminal : présente le badge, puis pose le doigt dans les 10 secondes.

### Codes visuels et sonores

| État | LED | Son |
|---|---|---|
| Veille | Bleu respiration | — |
| Badge reconnu | Cyan clignotant | Bip court |
| Accès autorisé | Vert | Deux notes montantes |
| Accès refusé | Rouge, 3 flashs | Bip grave |
| Badge cloné | Rouge / violet | Sirène courte |
| Lockdown | Rouge fixe | Bip toutes les 2 s |
| Enrôlement | Violet clignotant | Bip à chaque étape |
| WiFi perdu | Flash orange en veille | — |
| Intrusion pendant lockdown | Rouge stroboscopique | Sirène |
| Doigt de contrainte | **Identique à un accès normal** | **Identique** |

---

## Modèle de menace

| Menace | Contre-mesure | Limite connue |
|---|---|---|
| Copie de l'UID d'un badge | L'UID seul ne suffit pas : clé de secteur dérivée par badge + secret aléatoire vérifié par hachage | — |
| Copie complète du badge (clés comprises) | Compteur anti-rejeu : dès que l'original et la copie ont servi, les compteurs divergent → alerte et révocation | Le chiffrement Crypto1 de la MIFARE Classic est cassé : une copie utilisée **avant** l'original passe une fois. Évolution : badges MIFARE DESFire EV2/EV3 |
| Badge volé | Il faut aussi l'empreinte du propriétaire | — |
| Force brute (badges ou doigts) | Lockdown exponentiel persistant, même après redémarrage | — |
| Ouverture sous la menace | Doigt de contrainte : alerte silencieuse | Nécessite d'avoir enrôlé ce doigt |
| Repérage devant le terminal | Alerte « présence suspecte » après 60 s | Faux positifs possibles (passage fréquent) |
| Usurpation d'un UID pour faire révoquer quelqu'un | Une copie d'UID déclenche une alerte **sans** révoquer le vrai badge | — |
| Attaque du mot de passe admin | Hachage SHA-256 salé et itéré (5 000 tours), comparaison en temps constant, IP bloquée 5 min après 5 échecs | PBKDF2 ou Argon2 seraient plus robustes |
| Vol de session | Jeton aléatoire 128 bits, cookie `HttpOnly` + `SameSite=Strict`, expiration après 30 min d'inactivité | — |
| CSRF | En-tête `X-TripleLock` obligatoire sur les requêtes POST + `SameSite=Strict` | — |
| XSS via un nom d'utilisateur | Nettoyage côté ESP32, échappement côté navigateur, CSP | — |
| Injection de formule dans l'export CSV | Préfixes `= + - @` retirés | — |
| Écoute du réseau | — | **HTTP en clair sur le réseau local.** À utiliser sur un réseau de confiance. Évolution : HTTPS |
| Fuite des secrets via GitHub | `secrets.h` ignoré par Git, modèle `secrets.example.h` fourni | — |
| Coupure de courant pour réinitialiser | Compteurs et lockdown persistants, cause du redémarrage journalisée | — |
| Perte du WiFi | Mode dégradé : authentification locale maintenue | Pas d'alerte à distance pendant la coupure |

---

## API

Toutes les routes, sauf `/` et `/api/login`, demandent une session. Les requêtes POST demandent l'en-tête `X-TripleLock: 1` et un corps `application/x-www-form-urlencoded`.

| Méthode | Route | Rôle |
|---|---|---|
| POST | `/api/login` | `user`, `pass` → cookie de session |
| POST | `/api/logout` | Ferme la session |
| GET | `/api/me` | Session courante |
| POST | `/api/password` | `old`, `new` |
| GET | `/api/status` | État complet du terminal |
| GET | `/api/users` | Liste des utilisateurs |
| POST | `/api/enroll` | `name`, `role` (0 admin, 1 résident, 2 invité), `duress` (0/1) |
| POST | `/api/enroll/cancel` | Annule l'enrôlement |
| POST | `/api/users/revoke` | `id` |
| POST | `/api/users/delete` | `id` (supprime aussi les empreintes) |
| POST | `/api/lockdown` | `on` (1 / 0) |
| POST | `/api/test` | Teste la LED et le buzzer |
| GET | `/api/logs?limit=200` | Journal (JSON, du plus récent au plus ancien) |
| GET | `/api/logs.csv` | Export du journal |
| WS | `/ws` | Messages `status`, `log`, `enroll` en temps réel |

---

## Structure du code

```
TripleLock/
├── TripleLock.ino         machine à états, présence, réseau, écran
├── triplelock_config.h    broches et réglages
├── secrets.example.h   modèle des secrets (secrets.h est ignoré)
├── rfid_auth.*         badges : clés dérivées, secret, compteur anti-rejeu
├── fp_sensor.*         capteur d'empreintes AS608
├── feedback.*          LED RGB et buzzer non bloquants
├── oled_ui.*           écrans et icônes de l'OLED
├── storage.*           utilisateurs (NVS) et journal d'audit (LittleFS)
├── crypto_utils.*      SHA-256, HMAC, comparaison en temps constant
├── web_admin.*         serveur web, API, WebSocket, sessions
└── web_ui.h            interface d'administration
```

---

## Pistes d'évolution

- HTTPS sur l'ESP32, ou passage par un reverse proxy local
- Alertes Telegram pour les événements critiques
- Plages horaires pour les invités (le rôle existe déjà)
- Badges MIFARE DESFire (cryptographie AES)
- Commande d'une serrure 12 V via relais, en mode « fail-secure »

## Avertissement

Projet pédagogique de démonstration. Les tests d'attaque (clonage, force brute) sont à faire uniquement sur ton propre matériel.
