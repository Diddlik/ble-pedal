#include "PowerManager.h"
#include "DebugLog.h"
#include <driver/gpio.h>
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

const char* PowerManager::wakeupReasonString() {
    switch (esp_sleep_get_wakeup_cause()) {
        case ESP_SLEEP_WAKEUP_GPIO:      return "GPIO (Fußschalter / Deep Sleep)";
        case ESP_SLEEP_WAKEUP_TIMER:     return "Timer";
        case ESP_SLEEP_WAKEUP_UNDEFINED: return "Kaltstart / Reset";
        default:                         return "Sonstiger Reset";
    }
}

void PowerManager::enterDeepSleep() {
    // Sicherstellen, dass der Fußschalter nicht gedrückt ist – sonst würde
    // das Gerät in einen Modus wechseln, der ein zuverlässiges Key Up
    // verhindert. (main.cpp prüft das zusätzlich.)
    if (digitalRead(PIN_PTT) == LOW) {
        dbg("Deep Sleep abgebrochen: Fußschalter ist noch gedrückt.\n");
        return;
    }

    // Internen Pull-Up explizit setzen, damit GPIO5 im Deep Sleep definiert
    // HIGH bleibt und erst beim Treten (LOW) weckt.
    gpio_pullup_en((gpio_num_t)PIN_PTT);
    gpio_pulldown_dis((gpio_num_t)PIN_PTT);

    // Weckung über GPIO5 bei LOW-Pegel (Fußschalter nach GND gedrückt).
    // GPIO5 ist auf dem ESP32-C3 ein RTC-fähiger Pin (GPIO0–5).
    const esp_err_t err = esp_deep_sleep_enable_gpio_wakeup(
        (1ULL << PIN_PTT), ESP_GPIO_WAKEUP_GPIO_LOW);
    if (err != ESP_OK) {
        dbg("FEHLER: esp_deep_sleep_enable_gpio_wakeup fehlgeschlagen (%d) – Deep Sleep abgebrochen.\n",
            (int)err);
        return;
    }

#if PIN_STATUS_LED >= 0
    digitalWrite(PIN_STATUS_LED, LOW);
#endif

    dbg("Gehe in Deep Sleep (Weckung: GPIO%d LOW)...\n", PIN_PTT);
    Serial.flush();
    delay(80);

    // BLE-Stack sauber beenden vor dem Tiefschlaf.
    btStop();

    esp_deep_sleep_start();
    // Kehrt nicht zurück
}