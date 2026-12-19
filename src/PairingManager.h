/*
 * PairingManager – Zustandsmaschine für die Pairing-Geste und den Pairing-Modus
 *
 * Geste: Fußschalter innerhalb der ersten PAIRING_START_WINDOW_MS nach dem
 * Einschalten (oder schon beim Booten) drücken und anschließend
 * PAIRING_HOLD_TIME_MS ununterbrochen halten. Vorzeitiges Loslassen bricht
 * die Geste endgültig ab (diese Boot-Session kann nicht mehr pairen).
 *
 * Während der Geste und bis zum Loslassen nach der Aktivierung werden keine
 * HID-Ereignisse gesendet (pttBlocked() == true). Nach dem Aufwachen aus dem
 * Energiesparmodus wird keine Geste mehr erkannt (skipGesture-Flag).
 */
#pragma once

#include <Arduino.h>
#include "config.h"
#include "PedalManager.h"

enum class PairingPhase {
    NORMAL,    // Normalbetrieb, Reconnect
    GESTURE,   // Geste erkannt, Haltezeit läuft (HID gesperrt)
    ACTIVE     // Pairing-Modus aktiv (Timeout -> NORMAL)
};

class PairingManager {
public:
    // skipGesture = true, wenn das Gerät aus dem Energiesparmodus kam
    // (dann darf in dieser Session keine Pairing-Geste erkannt werden).
    void begin(PedalManager& pedal, uint32_t now, bool skipGesture);

    // Regelmäßig aufrufen; `event` ist das entprellte Pedal-Ereignis.
    void update(uint32_t now, PedalEvent event);

    PairingPhase phase() const;
    bool pairingActive() const;        // Pairing-Modus läuft
    bool gestureInProgress() const;    // Geste zählt noch (HID sperren)

    // true, solange kein PTT möglich ist:
    //  - während der Geste, oder
    //  - nach Aktivierung, bis der Schalter losgelassen wurde.
    bool pttBlocked() const;

    // Einmal-Abruf-Flanken für main.cpp:
    bool takeJustEnteredPairing();     // Geste abgeschlossen -> Pairing aktivieren
    bool takeJustExitedPairing();      // Pairing-Modus beendet (Timeout oder Erfolg)

    // Wird von main aufgerufen, sobald in Pairing-Modus verbunden wurde:
    // beendet den Pairing-Modus (Kopplung erfolgreich).
    void onConnected();

private:
    void enterPairing(uint32_t now);
    void exitPairing();

    PedalManager* _pedal = nullptr;
    PairingPhase  _phase = PairingPhase::NORMAL;
    uint32_t _bootMs = 0;
    uint32_t _gestureStartMs = 0;
    uint32_t _pairingStartMs = 0;
    bool _gestureCancelled = false;    // Geste in dieser Boot-Session abgebrochen
    bool _waitingRelease = false;     // nach Aktivierung: erst Loslassen abwarten
    bool _justEntered = false;
    bool _justExited = false;
};