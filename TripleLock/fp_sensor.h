#pragma once
#include <Arduino.h>

// Capteur d'empreintes AS608 (bibliothèque Adafruit Fingerprint)
bool    fpBegin();
bool    fpReady();

// Recherche d'une empreinte : 0 = pas de doigt, 1 = trouvée (id, conf),
// -1 = doigt inconnu, -2 = erreur capteur
int     fpScan(uint16_t& id, uint16_t& confidence);

uint8_t fpCapture(uint8_t slot);   // capture l'image dans le tampon 1 ou 2 (code FINGERPRINT_*)
bool    fpNoFinger();              // true si aucun doigt n'est posé
bool    fpStoreModel(uint16_t id); // fusionne les tampons 1 et 2, enregistre au numéro id
bool    fpDelete(uint16_t id);
