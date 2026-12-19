#include "PowerManager.h"
#include <esp_sleep.h>

RTC_DATA_ATTR bool PowerManager::_wokeFromSleep = false;

bool PowerManager::handleWakeFlag() {
    const esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
    if (cause == ESP_SLEEP_WAKEUP_GPIO) {
        _wokeFromSleep = true;
    } else {
        _wokeFromSleep = false;
    }
    return _wokeFromSleep;
}

void PowerManager::enterDeepSleep() {
    // Sicherstellen, dass der Fußschalter nicht gedrückt ist – sonst würde
    // das Gerät in einen Modus wechseln, der ein zuverlässiges Key Up
    // verhindert. (main.cpp prüft das zusätzlich.)
    if (digitalRead(PIN_PTT) == LOW) {
        return;
    }

    // Neutralen HID-Zustand senden, falls noch etwas „hängen" könnte.
    // (Die BLE-Verbindung wird beim Deep Sleep regulär getrennt;
    //  Windows bemerkt den Linkverlust und verbindet nach dem Aufwachen
    //  automatisch mit den gespeicherten Bonds neu.)

    // Weckung über GPIO5 bei LOW-Pegel (Fußschalter nach GND gedrückt).
    // GPIO5 ist auf dem ESP32-C3 ein RTC-fähiger Pin und für den Deep-Sleep-
    // Weckung freigegeben (GPIO0–5).
    esp_deep_sleep_enable_gpio_wakeup((1ULL << PIN_PTT), ESP_GPIO_WAKEUP_GPIO_LOW);

    // Der interne Pull-Up von Arduino (pinMode INPUT_PULLUP) bleibt beim
    // Deep Sleep über den IO-Mux erhalten; beim Loslassen bleibt GPIO5
    // damit definiert HIGH.
    esp_deep_sleep_start();
    // Kehrt nicht zurück
}