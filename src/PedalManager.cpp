#include "PedalManager.h"

void PedalManager::begin() {
    pinMode(PIN_PTT, INPUT_PULLUP);
    _raw = (digitalRead(PIN_PTT) == LOW);
    _stablePressed = _raw;
    _pressedAtBoot = _raw;
    _holdStartMs = _raw ? millis() : 0;
    _rawSinceMs = 0;
}

PedalEvent PedalManager::update() {
    const uint32_t now = millis();
    const bool raw = (digitalRead(PIN_PTT) == LOW);

    if (raw != _stablePressed) {
        if (_rawSinceMs == 0) {
            _rawSinceMs = now;                 // ersten Rohwert-Abort merken
        } else if (now - _rawSinceMs >= DEBOUNCE_MS) {
            // Rohwert ist seit DEBOUNCE_MS stabil -> Flanke übernehmen
            _stablePressed = raw;
            _rawSinceMs = 0;
            if (raw) {
                _holdStartMs = now;
                return PedalEvent::PRESSED;
            }
            _holdStartMs = 0;
            return PedalEvent::RELEASED;
        }
    } else {
        _rawSinceMs = 0;
    }
    return PedalEvent::NONE;
}

bool PedalManager::isPressed() const {
    return _stablePressed;
}

bool PedalManager::pressedAtBoot() const {
    return _pressedAtBoot;
}

uint32_t PedalManager::holdStartMs() const {
    return _holdStartMs;
}