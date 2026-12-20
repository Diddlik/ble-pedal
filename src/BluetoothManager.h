/*
 * BluetoothManager – BLE-HID-Tastatur + Battery Service über die Bibliothek
 * "ESP32 BLE Keyboard" (Bluedroid-Stack, ESP32-C3-kompatibel).
 *
 * - Gerätename: DEVICE_NAME ("PTT Bluetooth Pedal")
 * - Standardkonformes BLE-HID-Keyboard (keine Treiber auf Windows nötig)
 * - Battery Service (0x180F) mit Battery Level (0x2A19, Read+Notify) wird
 *   von der Bibliothek bzw. dem Arduino-CORE automatisch angelegt; der Wert
 *   wird per setBatteryLevel() aktualisiert (setValue + Notify).
 * - Kopplung: Bonding ist aktiv (Secure Connections + Bond, ohne MITM =
 *   "Just Works"; das Pedal hat kein Display/Keyboard für MITM-Dialoge).
 *   Bluedroid speichert die Kopplungsinformationen dauerhaft im NVS; nach
 *   Neustart/Reconnect kann der PC sich ohne erneutes Pairing verbinden.
 *   Beim Betreten des Pairing-Modus wird der gemerkte Bond-Key gelöscht,
 *   damit eine frische Kopplung nicht an einem veralteten Key scheitert.
 * - Reconnect: Die Bibliothek startet nach jedem Verbindungsende automatisch
 *   wieder Advertising; Windows verbindet sich erneut.
 * - Pairing-Modus: wird bei bestehender Verbindung kontrolliert getrennt
 *   (esp_ble_gap_disconnect), damit eine neue Kopplung möglich wird.
 */
#pragma once

#include <Arduino.h>
#include <BleKeyboard.h>
#include "config.h"

// Unterklasse, um die Peer-Adresse der Gegenstelle zu speichern (für
// kontrolliertes Trennen im Pairing-Modus).
class PedalKeyboard : public BleKeyboard {
public:
    using BleKeyboard::BleKeyboard;

protected:
    void onConnect(BLEServer* pServer, esp_ble_gatts_cb_param_t* param) override;
    void onDisconnect(BLEServer* pServer, esp_ble_gatts_cb_param_t* param) override;

private:
    bool _peerValid = false;
    esp_bd_addr_t _peerAddr = {0};

    friend class BluetoothManager;
};

class BluetoothManager {
public:
    BluetoothManager();

    void begin();

    // isConnected ist in der Bibliothek nicht const -> auch hier nicht const
    bool isConnected();

    // PTT-Ausgabe
    void pressPtt();       // Key Down (mit optionalem Modifier)
    void releasePtt();     // Key Up
    void sendNeutral();    // neutraler HID-Zustand (releaseAll), z. B. nach Reconnect

    // Battery Service
    void setBatteryPercent(uint8_t percent);   // aktualisiert 0x2A19 + Notify

    // KeyConfig: PTT-Taste zur Laufzeit ändern (BLE 0xFFE1/0xFFE2) + NVS
    uint8_t pttUsage() const { return _pttUsage; }        // aktiver HID-Usage
    bool setPttKey(uint8_t usage);                        // validiert + speichert
    static String usageToKeyString(uint8_t usage);        // z. B. "F13"
    static bool parseKeyString(const String& in, uint8_t& usage); // "F14"/105/0x69

    // Pairing-Modus
    void enterPairingMode();   // löscht alten Bond-Key + trennt ggf. Verbindung
    void exitPairingMode();    // zurück in normalen Verbindungsmodus (Advertising läuft)

    // Löscht den im NVS gemerkten Bond-Key der letzten Gegenstelle.
    // Nötig, wenn das Pedal auf der PC-Seite entfernt wurde: hält das Pedal
    // sonst den veralteten Bond-Key, scheitert jede neue Kopplung mit
    // SMP-Fehlern ("unknown device") in Endlosschleife.
    void forgetStoredBond();

    void logStatus(const char* what);

private:
    PedalKeyboard _keyboard;
    bool _began = false;
    uint8_t _pttUsage = (uint8_t)(PTT_KEY - 136);  // HID-Usage; Default F13 (0x68)
    BLECharacteristic* _keyCfgChar = nullptr;
    void setupKeyConfig();   // Service 0xFFE1/0xFFE2 auf dem HID-Server anlegen
};

// Diagnose: gibt die vom Stack verwalteten Bond-Keys aus (Adresse je Eintrag).
// "boot": beim Hochfahren, "connect": bei jeder Verbindung. Steht hier 0,
// der PC aber als "gekoppelt" gilt, besitzt der PC einen verwaisten Key und
// jede Verbindung scheitert an der Verschlüsselung.
void logBondState(const char* when);