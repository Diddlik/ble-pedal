/*
 * config.h – zentrale Konfiguration für das ESP32-C3 Bluetooth-PTT-Fußpedal
 *
 * Alle anpassbaren Parameter hier bündeln. Die Pinbelegung ist durch die
 * verlötete Hardware vorgegeben und darf nicht verändert werden.
 */
#pragma once

// Liefert KEY_F13, press()/release() etc. (nur wirksam, wenn BT aktiviert ist)
#include <BleKeyboard.h>

// ====================== Gerät ======================
#define DEVICE_NAME             "PTT Bluetooth Pedal"
#define DEVICE_MANUFACTURER     "ESP32-C3 PTT Pedal"

// ====================== Pins (verbindlich) ======================
#define PIN_PTT                 5     // Cherry-Fußschalter, INPUT_PULLUP: LOW = gedrückt
#define PIN_SDA                 8     // I²C SDA  (MAX17048). Strapping-Pin!
                                      // Nicht zusätzlich für LEDbelegung nutzen.
#define PIN_SCL                 9     // I²C SCL  (MAX17048). Strapping-Pin!
                                      // Muss beim Reset HIGH sein (Pull-up durch
                                      // MAX17048 bzw. internen Pull-up aktiv lassen).

// Optionale Status-LED (z. B. GPIO4 oder GPIO3 mit Vorwiderstand).
// -1 = deaktiviert (Standard; der Super Mini hat keine steuerbare User-LED).
// Niemals GPIO8 verwenden!
#define PIN_STATUS_LED          (-1)

// ====================== Pairing ======================
#define PAIRING_START_WINDOW_MS 3000      // Geste nur in den ersten 3 s nach dem Boot
#define PAIRING_HOLD_TIME_MS    10000     // 10 s ununterbrochen halten (verbindlich)
#define PAIRING_TIMEOUT_MS      120000    // Pairing-Modus endet nach 120 s

// ====================== Fußschalter / PTT ======================
#define DEBOUNCE_MS             20        // Software-Entprellung

// Standardtaste F13. Achtung: Die Bibliothek kodiert Nicht-Zeichen-Tasten als
// 136 + HID-Usage (KEY_F13 = 0xF0 -> Usage 0x68). Werte unter 128 werden von
// press()/release() als ASCII-Zeichen interpretiert (das war der "h"-Bug:
// 0x68 = 104 = ASCII 'h').
// Werks-Default, wird nur beim allerersten Boot verwendet (ohne NVS-Eintrag).
// Die AKTIVE Taste wird danach per BLE-KeyConfig geaendert und im NVS gemerkt
// (siehe unten) – eine Änderung hier wirkt erst nach Loeschen des NVS-Eintrags.
#define PTT_KEY                 KEY_F13

// Optionaler Modifier für Tastenkombinationen, z. B. KEY_LEFT_CTRL (0x80)
// oder KEY_LEFT_ALT (0x82). 0x00 = keine Kombination.
#define PTT_MODIFIER            0x00

// ====================== NVS-Speicher ======================
#define NVS_NAMESPACE           "pedalcfg"
#define KEYCFG_NVS_KEY          "pttkey"
#define NVS_KEY_DEEPSLEEP_EN    "ds_en"
#define NVS_KEY_DEEPSLEEP_SEC   "ds_sec"
#define NVS_KEY_WIFI_SSID       "wifi_ssid"
#define NVS_KEY_WIFI_PASS       "wifi_pass"

// ====================== Taste per BLE ändern (ohne Reflash) ======================
// Die aktive PTT-Taste liegt im NVS (Namespace "pedalcfg", Key KEYCFG_NVS_KEY)
// und wird bei jedem Boot geladen. Änderung ohne Reflash: BLE-Client verbinden
// (z. B. MS-Store-App "Bluetooth LE Explorer" oder nRF Connect), während das
// Pedal NICHT vom PC verbunden ist (Bluetooth am PC aus, bzw. Pedal gerade
// gebootet). Charakteristik 0xFFE2 schreiben: "F14", "F5", dezimal 105 oder
// hex 0x69; Lesen liefert den aktuellen Wert als Text. Gültig: F1-F24 bzw.
// HID-Usage 0x04-0x77 (der Report-Descriptor deckt diesen Bereich ab).
#define KEYCFG_SERVICE_UUID     0xFFE1
#define KEYCFG_CHAR_UUID        0xFFE2

// ====================== Akku (MAX17048) ======================
#define BATTERY_UPDATE_INTERVAL_MS 60000 // Messintervall
#define BATTERY_LOW_PERCENT      15      // Warnschwelle (LED)
#define BATTERY_CRITICAL_PERCENT  5      // Kritische Schwelle (LED)
#define MAX17048_ADDR            0x36    // I²C-Adresse des MAX17048
#define BATTERY_VALID_MIN_MV     2500    // Plausibilitätsgrenzen; darunter/ darüber
#define BATTERY_VALID_MAX_MV     4350    // keine gültigen Messwerte senden

// ====================== Energiemanagement ======================
#define INACTIVITY_TIMEOUT_MS   300000   // Werks-Default: 5 Minuten ohne Betätigung -> Deep Sleep
// 1 = Werks-Default Deep Sleep aktiv (Laufzeit-Schalter über Web-UI/NVS).
#define ENABLE_DEEP_SLEEP       1
#define DEEPSLEEP_MIN_SEC       10
#define DEEPSLEEP_MAX_SEC       86400

// ====================== WLAN / Web-UI / OTA ======================
#define WIFI_ACTIVE_DURATION_MS     300000   // Erste 5 Minuten nach dem Einschalten an
#define WIFI_STA_CONNECT_TIMEOUT_MS 12000    // 12 s STA-Timeout -> Fallback auf AP
#define WIFI_AP_SSID                "PTT-Pedal"
#define WIFI_HOSTNAME               "ptt-pedal"
#define WIFI_TX_POWER               WIFI_POWER_8_5dBm
#define OTA_PORT                    3232

// ====================== Bluetooth ======================
// Sendeleistung: bedarfsgerecht. 0 dBm ist für ein Gerät in PC-Nähe
// batteriefreundlich ausreichend. Werte: ESP_PWR_LVL_N24 (-24 dBm) ... ESP_PWR_LVL_P21 (+21 dBm)
#define BLE_TX_POWER            ESP_PWR_LVL_N0

// ====================== LED-Muster (nur wenn PIN_STATUS_LED >= 0) ======================
#define LED_BLINK_SLOW_MS       800      // Verbindungsaufbau / wartet auf Reconnect
#define LED_BLINK_FAST_MS       150      // Pairing-Modus
#define LED_FLASH_MS            120      // kurz aufleuchten bei Verbindung
#define LED_LOW_BATTERY_PERIOD_MS 3000  // Akku < 15 %: periodisch kurz
#define LED_CRITICAL_PERIOD_MS   1000   // Akku < 5 %: mehrfach blinken