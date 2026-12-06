#pragma once
#include <Arduino.h>

// Serveur web d'administration : page HTML, API REST, WebSocket temps réel.
// Sécurité : mot de passe haché et salé, sessions par cookie HttpOnly/SameSite,
// blocage des IP après échecs de connexion, en-tête anti-CSRF, en-têtes de sécurité.
void webBegin();
void webLoop();
void webBroadcast(const String& msg);
int  webClientCount();
