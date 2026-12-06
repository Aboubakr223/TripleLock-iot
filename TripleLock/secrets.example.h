#pragma once
// =====================================================================
//  Copie ce fichier en "secrets.h" et remplis tes valeurs.
//  secrets.h est dans .gitignore : il ne doit JAMAIS être commité.
// =====================================================================

#define WIFI_SSID              "NomDeTonWiFi"
#define WIFI_PASSWORD          "MotDePasseWiFi"

// Identifiants admin de l'interface web au premier démarrage.
// Le changement du mot de passe est demandé à la première connexion.
#define ADMIN_DEFAULT_USER     "admin"
#define ADMIN_DEFAULT_PASSWORD "ChangeMoi-2026"

// Clé maître des badges : sert à dériver une clé MIFARE différente
// pour chaque badge (HMAC-SHA256 de l'UID). Mets une longue chaîne
// aléatoire et ne la change plus : sinon les badges enrôlés ne
// s'ouvrent plus.
#define CARD_MASTER_SECRET     "remplace-moi-par-une-longue-chaine-aleatoire-de-40-caracteres"
