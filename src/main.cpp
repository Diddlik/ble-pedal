/*
 * main.cpp – ESP32-C3 Bluetooth-PTT-Fußpedal
 *
 * Verdrahtet die Module:
 *   PedalManager     – Fußschalter GPIO5 (entprellt)
 *   PairingManager   – Pairing-Geste (3-s-Fenster + 10-s-Halten)
 *   BluetoothManager – BLE-HID-Tastatur + Battery Service
 *   BatteryManager   – MAX17048 über I²C (GPIO8/GPIO9)
 *   PowerManager     – Deep Sleep nach 5 min Inaktivität
 *
 * Verhalten:
 *   - Nach dem Boot: normaler Reconnect auf den letzten bond.
 *   - Pairing-Geste: Schalter innerhalb der ersten 3 s drücken und 10 s
 *     halten (auch bei schon beim Booten gedrücktem Schalter). Loslassen
 *     vor Ablauf bricht die Geste ab. Während Geste/Pairing keine HID.
 *   - PTT: F13 (konfigurierbar) Key Down/Up, nur bei Verbindung.
 *   - Akku: alle 60 s messen, gültige Werte per Battery Service melden.
 *   - Energie: 5 min ohne Betätigung -> Deep Sleep, Weckung über den
 *     Fußschalter. Nach dem Aufwachen keine Pairing-Geste; ein bei der
 *     Reconnect gedrückter Schalter löst den Tastendruck aus.
 */

#include <Arduino.h>
#include "DebugLog.h"
#include "config.h"
#include "PedalManager.h"
#include "PairingManager.h"
#include "BluetoothManager.h"
#include "BatteryManager.h"
#include "PowerManager.h"
#include "SettingsManager.h"
#include "WifiWebManager.h"

static PedalManager     pedal;
static PairingManager   pairing;
static BluetoothManager bluetooth;
static BatteryManager   battery;
static SettingsManager  settings;
static WifiWebManager   wifiWeb;

static uint32_t lastActivityMs = 0;
static bool     keyDownSent    = false;
static bool     wasConnected   = false;
static int      lastSentBattery = -1;
static bool     wakePressPending = false;   // Schalter war bei Weckung gedrückt

// ----- Optionale Status-LED (nur wenn PIN_STATUS_LED >= 0) -----
#if PIN_STATUS_LED >= 0
static uint32_t ledFlashUntilMs = 0;   // kurzer Blitz bei Verbindungsaufbau
static uint32_t ledNextToggleMs = 0;
static bool     ledOn = false;

static void ledWrite(bool on) {
    digitalWrite(PIN_STATUS_LED, on ? HIGH : LOW);
    ledOn = on;
}

static void ledUpdate(uint32_t now, bool connected, bool pairingActive, int batteryPct) {
    // Kurzer Blitz bei Verbindungsaufbau hat Vorrang
    if ((int32_t)(ledFlashUntilMs - now) > 0) {
        ledWrite(true);
        return;
    }
    if (pairingActive) {
        // Schnelles Blinken: Pairing-Modus
        if ((int32_t)(now - ledNextToggleMs) >= 0) {
            ledNextToggleMs = now + LED_BLINK_FAST_MS;
            ledWrite(!ledOn);
        }
        return;
    }
    if (!connected) {
        // Langsames Blinken: wartet auf Verbindung / Verbindungsaufbau
        if ((int32_t)(now - ledNextToggleMs) >= 0) {
            ledNextToggleMs = now + LED_BLINK_SLOW_MS;
            ledWrite(!ledOn);
        }
        return;
    }
    // Verbunden: niedriger Akku -> periodisches Blinken, sonst aus
    if (batteryPct >= 0 && batteryPct <= BATTERY_CRITICAL_PERCENT) {
        if ((int32_t)(now - ledNextToggleMs) >= 0) {
            ledNextToggleMs = now + LED_CRITICAL_PERIOD_MS;
            ledWrite(!ledOn);
        }
        return;
    }
    if (batteryPct >= 0 && batteryPct <= BATTERY_LOW_PERCENT) {
        if ((int32_t)(now - ledNextToggleMs) >= 0) {
            ledNextToggleMs = now + LED_LOW_BATTERY_PERIOD_MS;
            ledWrite(!ledOn);
        }
        return;
    }
    ledWrite(false);
}
#endif // PIN_STATUS_LED

void setup() {
    Serial.begin(115200);
    UsbLog.begin();
    delay(300);   // Stromversorgung stabilisieren, Serial sichtbar machen

    // Aufwachen aus Deep Sleep erkennen (RTC-Flag)
    const bool wokeFromSleep = PowerManager::handleWakeFlag();
    dbg("Aufwachgrund: %s\n", PowerManager::wakeupReasonString());
    if (wokeFromSleep) {
        dbg("Boot nach Energiesparmodus (Deep Sleep).\n");
    } else {
        dbg("Normaler Boot.\n");
    }

#if PIN_STATUS_LED >= 0
    pinMode(PIN_STATUS_LED, OUTPUT);
    digitalWrite(PIN_STATUS_LED, LOW);
#endif

    pedal.begin();
    dbg("Pedal-Startzustand GPIO%d: %s\n", PIN_PTT,
        pedal.isPressed() ? "GEDRÜCKT (LOW)" : "locker (HIGH)");
    pairing.begin(pedal, millis(), wokeFromSleep);

    // Bei Weckung mit gedrücktem Schalter: diesen Druck nach dem Reconnect
    // nicht verlieren -> als ausstehenden Tastendruck merken.
    if (wokeFromSleep && pedal.pressedAtBoot()) {
        wakePressPending = true;
    }

    bluetooth.begin();
    settings.begin();
    battery.begin();
    battery.update(millis());   // erste Messung sofort, damit der Akkustand
                                // beim Verbindungsaufbau bereitsteht
    if (battery.hasValidReading()) {
        const float v = battery.voltageVolts();
        if (isnan(v)) {
            dbg("Akku-Erstmessung: %d %% (Spannung ungueltig)\n", battery.percent());
        } else {
            dbg("Akku-Erstmessung: %d %%, %.2f V\n", battery.percent(), v);
        }
    } else {
        dbg("Akku-Erstmessung FEHLGESCHLAGEN (Status: %d, Register: 0x%02X)\n",
            (int)battery.sensorStatus(), battery.lastStatusRegister());
    }

    // WLAN + Web-UI + OTA nur nach Kaltstart (erste 5 Minuten), nicht nach
    // dem Aufwachen aus dem Deep Sleep (sonst würde jede Nutzung WLAN wecken).
    if (!wokeFromSleep) {
        wifiWeb.begin(settings, bluetooth, battery, millis());
    }

    lastActivityMs = millis();
    dbg("Gerät \"%s\" bereit. PTT-Taste: %s (Usage 0x%02X). DeepSleep: %s (%lu s). Freier Heap: %u B\n",
        DEVICE_NAME, BluetoothManager::usageToKeyString(bluetooth.pttUsage()).c_str(),
        (unsigned)bluetooth.pttUsage(),
        settings.deepSleepEnabled() ? "AN" : "AUS",
        (unsigned long)settings.deepSleepTimeoutSec(),
        (unsigned)ESP.getFreeHeap());
}

void loop() {
    const uint32_t now = millis();

    // ----- Fußschalter + Pairing-Geste -----
    const PedalEvent event = pedal.update();
    if (event != PedalEvent::NONE) {
        lastActivityMs = now;
        dbg("Pedal-Flanke: %s\n",
            event == PedalEvent::PRESSED ? "gedrückt" : "locker");
    }
    pairing.update(now, event);

    if (pairing.takeJustEnteredPairing()) {
        dbg("Pairing-Modus aktiviert (Timeout nach 120 s).\n");
        bluetooth.enterPairingMode();
    }
    if (pairing.takeJustExitedPairing()) {
        dbg("Pairing-Modus beendet.\n");
    }

    // ----- Verbindungsflanken -----
    const bool connected = bluetooth.isConnected();
    if (pairing.pairingActive() && connected) {
        // Erfolgreich gekoppelt -> Pairing-Modus beenden
        pairing.onConnected();
    }

    if (connected != wasConnected) {
        if (connected) {
            // Neutralen HID-Zustand senden (nichts hängt fest)
            bluetooth.sendNeutral();
            keyDownSent = false;

            // Ausstehenden Druck nach Weckung auslösen
            if (wakePressPending && pedal.isPressed() && !pairing.pttBlocked()) {
                bluetooth.pressPtt();
                keyDownSent = true;
                dbg("Ausstehender Druck nach Weckung gesendet.\n");
            }
            wakePressPending = false;

            // Akkustand beim Verbindungsaufbau bereitstellen (Value + Notify)
            if (battery.hasValidReading()) {
                lastSentBattery = battery.percent();
                bluetooth.setBatteryPercent((uint8_t)lastSentBattery);
            }

#if PIN_STATUS_LED >= 0
            ledFlashUntilMs = now + LED_FLASH_MS;
#endif
            dbg("BLE verbunden.\n");
            logBondState("connect");
        } else {
            keyDownSent = false;
            wakePressPending = false;
            dbg("BLE getrennt – Automatik-Reconnect aktiv.\n");
        }
        wasConnected = connected;
    }

    // ----- PTT-Ausgabe -----
    if (connected && !pairing.pttBlocked()) {
        if (event == PedalEvent::PRESSED && !keyDownSent) {
            bluetooth.pressPtt();
            keyDownSent = true;
        } else if (event == PedalEvent::RELEASED && keyDownSent) {
            bluetooth.releasePtt();
            keyDownSent = false;
        }
        // Sicherheitsnetz: gedrückter Zustand ohne Flanke nicht hängen lassen
        if (keyDownSent && !pedal.isPressed()) {
            bluetooth.releasePtt();
            keyDownSent = false;
        }
    } else if (!connected) {
        keyDownSent = false;
    }

    // ----- Akku -----
    // Hinweis: update() gibt true NUR bei gültiger frischer Messung zurück.
    // Sensorfehler müssen außerhalb dieses Zweigs gemeldet werden, sonst
    // bleibt ein defekter Sensor völlig stumm (kein Log, kein BLE-Wert).
    const bool batteryFresh = battery.update(now);
    if (batteryFresh && battery.sensorStatus() == BatterySensorStatus::OK) {
        if (battery.percent() != lastSentBattery) {
            lastSentBattery = battery.percent();
            bluetooth.setBatteryPercent((uint8_t)lastSentBattery);
            const float v = battery.voltageVolts();
            if (isnan(v)) {
                dbg("Akku: %d %% (Spannung ungueltig)\n", battery.percent());
            } else {
                dbg("Akku: %d %%, %.2f V\n", battery.percent(), v);
            }
        }
        if (battery.percent() <= BATTERY_CRITICAL_PERCENT) {
            dbg("WARNUNG: Akku kritisch!\n");
        }
    } else {
        // Sensorfehler: höchstens einmal pro Messintervall melden, damit
        // eine defekte Verkabelung den Log nicht flutet. PTT läuft weiter.
        static uint32_t lastBatteryErrLogMs = 0;
        if (battery.sensorStatus() != BatterySensorStatus::OK &&
            battery.sensorStatus() != BatterySensorStatus::UNKNOWN &&
            (now - lastBatteryErrLogMs) >= BATTERY_UPDATE_INTERVAL_MS) {
            lastBatteryErrLogMs = now;
            dbg("Akkusensor-Fehler (Status: %d, Register: 0x%02X) – "
                "kein Wert gesendet.\n",
                (int)battery.sensorStatus(), battery.lastStatusRegister());
        }
    }

    // ----- WLAN / Web-UI / OTA (nur nach Kaltstart, max. 5 min) -----
    wifiWeb.update(now);
    if (wifiWeb.takeJustStopped()) {
        // Inaktivitätstimer nach WLAN-Abschaltung neu starten, damit das Pedal
        // nicht sofort in den Deep Sleep fällt.
        lastActivityMs = now;
    }

    // ----- Energiesparmodus -----
    // Nie bei deaktiviertem Deep Sleep, aktivem WLAN/OTA, Geste-/Pairing-Modus
    // oder gedrücktem Schalter (sonst wäre ein zuverlässiges Key Up unmöglich).
    if (settings.deepSleepEnabled() &&
        !wifiWeb.isActive() && !wifiWeb.otaInProgress() &&
        !pairing.gestureInProgress() && !pairing.pairingActive() &&
        !pedal.isPressed() &&
        (now - lastActivityMs) >= settings.deepSleepTimeoutMs()) {
        dbg("%lu s ohne Betätigung -> Deep Sleep (Weckung: Fußschalter).\n",
            (unsigned long)settings.deepSleepTimeoutSec());
        if (bluetooth.isConnected()) {
            bluetooth.sendNeutral();
        }
        PowerManager::enterDeepSleep();
        // Kehrt nicht zurück
    }

    delay(2);
}