#include "PairingManager.h"

void PairingManager::begin(PedalManager& pedal, uint32_t now, bool skipGesture) {
    _pedal = &pedal;
    _bootMs = now;
    _phase = PairingPhase::NORMAL;
    // Nach Aufwachen aus dem Deep Sleep ist die Pairing-Geste für die gesamte
    // Session gesperrt (auch bei erneutem Drücken innerhalb des 3-s-Fensters).
    _gestureCancelled = skipGesture;
    _waitingRelease = false;
    _justEntered = false;
    _justExited = false;

    // Beim Einschalten bereits gedrückter Schalter startet die Geste sofort
    // (Haltezeit beginnt mit dem entprellten Zustand, nicht mit dem
    // 3-Sekunden-Fenster). Nach dem Aufwachen aus dem Energiesparmodus
    // wird dagegen keine Geste mehr anerkannt.
    if (!skipGesture && pedal.pressedAtBoot()) {
        _phase = PairingPhase::GESTURE;
        _gestureStartMs = now;
    }
}

void PairingManager::update(uint32_t now, PedalEvent event) {
    switch (_phase) {
        case PairingPhase::NORMAL:
            // Geste nur innerhalb des Startfensters und nur wenn nicht abgebrochen
            if (!_gestureCancelled &&
                (now - _bootMs) <= PAIRING_START_WINDOW_MS &&
                event == PedalEvent::PRESSED) {
                _phase = PairingPhase::GESTURE;
                _gestureStartMs = now;
            }
            break;

        case PairingPhase::GESTURE:
            if (!_pedal->isPressed()) {
                // Vorzeitig losgelassen -> abbrechen und im Normalbetrieb bleiben.
                // Weitere Geste in dieser Session ausgeschlossen.
                _phase = PairingPhase::NORMAL;
                _gestureCancelled = true;
            } else if (now - _gestureStartMs >= PAIRING_HOLD_TIME_MS) {
                enterPairing(now);
            }
            break;

        case PairingPhase::ACTIVE:
            // Nach Aktivierung: erst Loslassen abwarten, dann wieder PTT-fähig
            if (_waitingRelease && !_pedal->isPressed()) {
                _waitingRelease = false;
            }
            // Timeout -> zurück in den normalen Verbindungsmodus
            if (now - _pairingStartMs >= PAIRING_TIMEOUT_MS) {
                exitPairing();
            }
            break;
    }
}

void PairingManager::enterPairing(uint32_t now) {
    _phase = PairingPhase::ACTIVE;
    _pairingStartMs = now;
    _waitingRelease = true;   // Schalter ist ja noch gedrückt (10-s-Geste)
    _justEntered = true;
}

void PairingManager::exitPairing() {
    if (_phase != PairingPhase::ACTIVE) return;
    _phase = PairingPhase::NORMAL;
    _waitingRelease = false;
    _justExited = true;
}

PairingPhase PairingManager::phase() const {
    return _phase;
}

bool PairingManager::pairingActive() const {
    return _phase == PairingPhase::ACTIVE;
}

bool PairingManager::gestureInProgress() const {
    return _phase == PairingPhase::GESTURE;
}

bool PairingManager::pttBlocked() const {
    if (_phase == PairingPhase::GESTURE) return true;
    if (_phase == PairingPhase::ACTIVE && _waitingRelease) return true;
    return false;
}

bool PairingManager::takeJustEnteredPairing() {
    bool v = _justEntered;
    _justEntered = false;
    return v;
}

bool PairingManager::takeJustExitedPairing() {
    bool v = _justExited;
    _justExited = false;
    return v;
}

void PairingManager::onConnected() {
    // Successful pairing during pairing mode -> leave pairing mode.
    // Bestehende Kopplungsinformationen bleiben im NVS (werden nicht gelöscht).
    if (_phase == PairingPhase::ACTIVE) {
        exitPairing();
    }
}