/*
 * PowerManager – Energiesparmodus für den batterybetriebenen Fußpedal-Controller
 *
 * Strategie (ESP32-C3 + Bluedroid):
 * - WLAN wird nicht initialisiert (und damit deaktiviert).
 * - Nach INACTIVITY_TIMEOUT_MS ohne Betätigung geht der Controller in
 *   Deep Sleep (~µA-Bereich). Aufwachen über GPIO5 (Fußschalter),
 *   Flanke: LOW (Taste wird nach GND gedrückt).
 * - Im Deep Sleep kann die BLE-Verbindung technisch nicht erhalten bleiben;
 *   das erneute Verbinden ist akzeptabel (Anforderung 7). Nach dem Aufwachen
 *   startet der Controller neu, BLE kommt mit den im NVS gespeicherten
 *   Bonds wieder hoch, Windows verbindet automatisch erneut.
 * - RTC-Merkmale signalisieren dem Boot, dass ein Aufwachen aus dem Sleep
 *   erfolgte: keine Pairing-Geste in dieser Session, und ein noch bei der
 *   Reconnect-Halte gedrückter Schalter wird nach Verbindungsaufbau als
 *   Tastendruck gewertet (erster Druck geht nicht verloren).
 */
#pragma once

#include <Arduino.h>
#include "config.h"

class PowerManager {
public:
    // Einmal zu Beginn von setup() aufrufen. Liefert true, wenn der Boot auf
    // eine Deep-Sleep-Weckung folgt (RTC-Flag).
    static bool handleWakeFlag();

    // Deep Sleep mit Weckung über GPIO5 (LOW). Kehrt nie zurück.
    // Voraussetzung: Fußschalter ist nicht gedrückt (sonst könnte ein
    // Key Up nicht mehr zuverlässig gesendet werden).
    static void enterDeepSleep();

    // RTC-Flag: bei dieser Session gab es einen Weckung aus dem Sleep.
    static bool wokeFromSleep() { return _wokeFromSleep; }

    // Menschenlesbarer Aufwachgrund für Boot-Logs und Web-UI.
    static const char* wakeupReasonString();

private:
    // RTC-Memory überlebt den Deep Sleep (RTC-Domäne bleibt versorgt)
    static RTC_DATA_ATTR bool _wokeFromSleep;
};