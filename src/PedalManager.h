/*
 * PedalManager – entprellter Fußschalter (GPIO5, INPUT_PULLUP, LOW = gedrückt)
 *
 * Liefert stabile Zustände und Flankeneignisse für Pairing-Geste und PTT.
 * Eine einzige update()-Methode muss regelmäßig (loop) aufgerufen werden.
 */
#pragma once

#include <Arduino.h>
#include "config.h"

enum class PedalEvent {
    NONE,
    PRESSED,   // Flanke: jetzt gedrückt
    RELEASED   // Flanke: jetzt losgelassen
};

class PedalManager {
public:
    void begin();

    // Regelmäßig aufrufen. Liefert das entprellte Ereignis dieser Iteration.
    PedalEvent update();

    bool isPressed() const;          // aktueller entprellter Zustand
    bool pressedAtBoot() const;      // war der Schalter beim Einschalten schon gedrückt?
    uint32_t holdStartMs() const;    // millis() zu Beginn der aktuellen Holdung, 0 = los

private:
    bool     _stablePressed = false;   // entprellter Zustand
    bool     _raw = true;              // letzter Rohwert (LOW = gedrückt)
    uint32_t _rawSinceMs = 0;          // wann trat der abweichende Rohwert auf? (0 = kein)
    uint32_t _holdStartMs = 0;
    bool     _pressedAtBoot = false;
};