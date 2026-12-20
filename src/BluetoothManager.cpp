#include "BluetoothManager.h"
#include "BLEDevice.h"
#include "BLEService.h"
#include "BLEUUID.h"
#include "DebugLog.h"
#include "nvs_flash.h"

// ----- PedalKeyboard: Peer-Adresse mitschreiben -----
// Hinweis: Der Stack ruft beide Callback-Varianten nacheinander auf –
// die 1-argumentige (Basis-Verhalten der Bibliothek) und die
// 2-argumentige. Hier wird nur die Adresse gespeichert.

void PedalKeyboard::onConnect(BLEServer* pServer, esp_ble_gatts_cb_param_t* param) {
    (void)pServer;
    if (param != nullptr) {
        memcpy(_peerAddr, param->connect.remote_bda, sizeof(esp_bd_addr_t));
        _peerValid = true;
        dbg("BLE-Verbindung von %02X:%02X:%02X:%02X:%02X:%02X\n",
            _peerAddr[0], _peerAddr[1], _peerAddr[2],
            _peerAddr[3], _peerAddr[4], _peerAddr[5]);
        // Peer-Adresse dauerhaft merken: beim Pairing kann der Bond-Key
        // genau für diese Adresse wieder gelöscht werden (forgetStoredBond).
        nvs_handle_t h;
        if (nvs_open("pedalcfg", NVS_READWRITE, &h) == ESP_OK) {
            nvs_set_blob(h, "peer", param->connect.remote_bda, 6);
            nvs_commit(h);
            nvs_close(h);
        }
    }
}

void PedalKeyboard::onDisconnect(BLEServer* pServer, esp_ble_gatts_cb_param_t* param) {
    (void)pServer;
    _peerValid = false;
    if (param != nullptr) {
        dbg("BLE getrennt, Grund-Code: %d\n", (int)param->disconnect.reason);
    }
    // Das Basis-Verhalten (connected=false, Advertising neu starten ->
    // automatischer Reconnect) übernimmt der Stack über die
    // 1-argumentige BleKeyboard::onDisconnect().
}

// ----- Diagnose: Bond-Zustand -----
void logBondState(const char* when) {
    int num = esp_ble_get_bond_device_num();
    if (num < 0) {
        dbg("Bonds [%s]: Abfrage fehlgeschlagen\n", when);
        return;
    }
    if (num == 0) {
        dbg("Bonds [%s]: keine gespeichert\n", when);
        return;
    }
    esp_ble_bond_dev_t list[8];
    int n = (num > 8) ? 8 : num;
    if (esp_ble_get_bond_device_list(&n, list) != ESP_OK) {
        dbg("Bonds [%s]: %d gespeichert, Liste nicht lesbar\n", when, num);
        return;
    }
    for (int i = 0; i < n; i++) {
        const uint8_t* a = list[i].bd_addr;
        dbg("Bonds [%s]: %02X:%02X:%02X:%02X:%02X:%02X\n",
            when, a[0], a[1], a[2], a[3], a[4], a[5]);
    }
}

// ----- Diagnose: SMP-Sicherheitsereignisse -----
// Der Kern BLEDevice.registert diesen Handler für JEDES GAP-Ereignis
// (zusätzlich zum internen Handling). Damit sieht man die komplette
// Sicherheitsabwicklung: Wer fordert Sicherheit an, welche Schlüssel
// werden geteilt, und – entscheidend – ob die Kopplung auf GERÄTESEITE
// tatsächlich erfolgreich abschließt (AUTH_CMPL mit success/fail_reason).
static void smpDiagHandler(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t* param) {
    switch (event) {
        case ESP_GAP_BLE_SEC_REQ_EVT: {
            const uint8_t* a = param->ble_security.ble_req.bd_addr;
            dbg("SMP: Sicherheitsanfrage von %02X:%02X:%02X:%02X:%02X:%02X\n",
                a[0], a[1], a[2], a[3], a[4], a[5]);
            break;
        }
        case ESP_GAP_BLE_KEY_EVT:
            dbg("SMP: Schlüssel-Typ %d\n", (int)param->ble_security.ble_key.key_type);
            break;
        case ESP_GAP_BLE_PASSKEY_REQ_EVT:
            dbg("SMP: Passkey-Anfrage (Gerät muss eingeben – hier undenkbar)\n");
            break;
        case ESP_GAP_BLE_NC_REQ_EVT:
            dbg("SMP: Numeric-Comparison (Passkey %u)\n",
                (unsigned)param->ble_security.key_notif.passkey);
            break;
        case ESP_GAP_BLE_AUTH_CMPL_EVT: {
            const auto& ac = param->ble_security.auth_cmpl;
            const uint8_t* a = ac.bd_addr;
            dbg("SMP: ABSCHLUSS success=%d key_present=%d fail_reason=%d "
                "Peer=%02X:%02X:%02X:%02X:%02X:%02X\n",
                (int)ac.success, (int)ac.key_present, (int)ac.fail_reason,
                a[0], a[1], a[2], a[3], a[4], a[5]);
            break;
        }
        default:
            // Alle weiteren GAP-Ereignisse mit Nummer ausgeben – so ist
            // sichtbar, ob der Handler überhaupt laufen und welche
            // Ereignisse der Stack bei einem Verbindungsversuch liefert.
            dbg("GAP[%d]\n", (int)event);
            break;
    }
}

// ----- Diagnose: GATTS-Server-Ereignisse -----
// Zeigt, was der Central (Windows) nach dem Verbindungsaufbau tut:
// MTU-Aushandel, Service-Discovery (Reads), CCCD-Abos (Writes).
// Bleibt hier alles still, trennt Windows, bevor es überhaupt
// GATT-Operationen startet.
static void gattsDiagHandler(esp_gatts_cb_event_t event, esp_gatt_if_t gatts_if,
                             esp_ble_gatts_cb_param_t* param) {
    (void)gatts_if;
    switch (event) {
        case ESP_GATTS_CONNECT_EVT:
            dbg("GATTS: Verbindung (conn_id=%d)\n", (int)param->connect.conn_id);
            break;
        case ESP_GATTS_DISCONNECT_EVT:
            dbg("GATTS: getrennt (Grund=%d)\n", (int)param->disconnect.reason);
            break;
        case ESP_GATTS_MTU_EVT:
            dbg("GATTS: MTU %d\n", (int)param->mtu.mtu);
            break;
        case ESP_GATTS_READ_EVT:
            dbg("GATTS: Read handle=0x%04X\n", (int)param->read.handle);
            break;
        case ESP_GATTS_WRITE_EVT:
            dbg("GATTS: Write handle=0x%04X len=%d\n",
                (int)param->write.handle, (int)param->write.len);
            break;
        case ESP_GATTS_EXEC_WRITE_EVT:
            dbg("GATTS: Exec-Write\n");
            break;
        default:
            break;
    }
}

// ----- KeyConfig-Callbacks (Charakteristik 0xFFE2) -----
// Schreiben: Taste zur Laufzeit ändern + im NVS speichern ("F14", "F5",
// dezimal 105 oder hex 0x69). Lesen: aktueller Wert als Text ("F13", ...).
class KeyConfigCallbacks : public BLECharacteristicCallbacks {
public:
    explicit KeyConfigCallbacks(BluetoothManager* owner) : _owner(owner) {}

    void onWrite(BLECharacteristic* ch) override {
        const String v = ch->getValue().c_str();
        uint8_t usage = 0;
        if (!BluetoothManager::parseKeyString(v, usage)) {
            dbg("KeyConfig: '%s' ungueltig – erwartet \"F1\"..\"F24\", Dezimal- "
                "oder Hex-Usage (0x04-0x77).\n", v.c_str());
            ch->setValue(std::string(BluetoothManager::usageToKeyString(_owner->pttUsage()).c_str()));
            return;
        }
        _owner->setPttKey(usage);
        dbg("KeyConfig: PTT-Taste = %s (Usage 0x%02X), im NVS gespeichert.\n",
            BluetoothManager::usageToKeyString(usage).c_str(), (unsigned)usage);
        ch->setValue(std::string(BluetoothManager::usageToKeyString(usage).c_str()));
    }

    void onRead(BLECharacteristic* ch) override {
        ch->setValue(std::string(BluetoothManager::usageToKeyString(_owner->pttUsage()).c_str()));
    }

private:
    BluetoothManager* _owner;
};

// ----- BluetoothManager -----

BluetoothManager::BluetoothManager()
    : _keyboard(DEVICE_NAME, DEVICE_MANUFACTURER, 100) {
}

void BluetoothManager::begin() {
    // Vollständiger Gerätename (der Konstruktor kürzt intern auf 15 Zeichen,
    // setName setzt ihn ungekürzt; wird vor begin() verwendet und landet als
    // GAP-Name im Advertising-Paket).
    _keyboard.setName(DEVICE_NAME);

    // Initialisiert BLE, HID-Service, Battery Service (0x180F/0x2A19) und
    // startet das Advertising. Bonding (SC+MITM+Bond) ist in der Bibliothek
    // aktiv; Bonds werden vom Stack dauerhaft im NVS abgelegt.
    _keyboard.begin();
    _began = true;

    // Aktive PTT-Taste aus NVS laden (kann per BLE-KeyConfig geaendert worden
    // sein); fehlender/ungueltiger Eintrag -> Werks-Default aus config.h
    {
        nvs_handle_t h;
        if (nvs_open("pedalcfg", NVS_READONLY, &h) == ESP_OK) {
            uint8_t u = 0;
            if (nvs_get_u8(h, KEYCFG_NVS_KEY, &u) == ESP_OK &&
                u >= 0x04 && u <= 0x77) {
                _pttUsage = u;
            }
            nvs_close(h);
        }
    }
    setupKeyConfig();

    // Diagnose: alle GAP-Sicherheitsereignisse protokollieren, um die
    // Kopplungsabwicklung (SMP) auf Geräte-Seite sichtbar zu machen.
    BLEDevice::setCustomGapHandler(smpDiagHandler);
    // Diagnose: GATTS-Server-Ereignisse (MTU/Discovery/Abos) protokollieren.
    BLEDevice::setCustomGattsHandler(gattsDiagHandler);
    dbg("Diagnose registriert (GAP+GATTS).\n");

    // Headless-Paarung: Das Pedal hat kein Display und keine Tastatur.
    // NoInputNoOutput + Bonding (ohne MITM, ohne Secure Connections) ergibt
    // die für kopflose HID-Geräte vorgesehene "Just Works"-Kopplung.
    //
    // WICHTIG (ESP32-C3): Bewusst LEGACY-Bonding (ESP_LE_AUTH_BOND) statt
    // SC_BOND/SC_MITM_BOND. Der Secure-Connections-Pfad in Bluedroid ist auf
    // dem ESP32-C3 defekt: bei der Key-Distribution kommt
    // "smp_derive_link_key_from_long_term_key failed" + "unknown device",
    // die Kopplung scheitert (fail_reason 85) und Windows dreht in eine
    // Reconnect-Schleife (Disconnect Grund 19). Bestätigter Workaround:
    // T-vK/ESP32-BLE-Keyboard#285 + espressif/arduino-esp32#7364.
    uint8_t iocap = ESP_IO_CAP_NONE;                 // NoInputNoOutput
    esp_ble_auth_req_t authReq = ESP_LE_AUTH_BOND;  // Legacy + Bond, ohne SC/MITM
    esp_err_t rc1 = esp_ble_gap_set_security_param(ESP_BLE_SM_IOCAP_MODE, &iocap, sizeof(iocap));
    esp_err_t rc2 = esp_ble_gap_set_security_param(ESP_BLE_SM_AUTHEN_REQ_MODE, &authReq, sizeof(authReq));
    dbg("Sicherheitsparameter gesetzt: iocap=%d auth=%d (rc: %d/%d)\n",
        (int)iocap, (int)authReq, (int)rc1, (int)rc2);

    // Sendeleistung bedarfsgerecht (batteriefreundlich, aber Reichweite für
    // einen PC in Schreibtisch-Nähe). Muss NACH BLEDevice::init erfolgen,
    // sonst greift der Aufruf nicht.
    BLEDevice::setPower(BLE_TX_POWER);

    // Diagnose: gespeicherte Bonds beim Boot ausgeben
    logBondState("boot");
}

bool BluetoothManager::isConnected() {
    return _began && _keyboard.isConnected();
}

void BluetoothManager::pressPtt() {
#if PTT_MODIFIER
    _keyboard.press((uint8_t)PTT_MODIFIER);
#endif
    // Lib-Konvention: Nicht-Zeichen-Taste = 136 + HID-Usage
    _keyboard.press((uint8_t)(_pttUsage + 136));
}

void BluetoothManager::releasePtt() {
    _keyboard.release((uint8_t)(_pttUsage + 136));
#if PTT_MODIFIER
    _keyboard.release((uint8_t)PTT_MODIFIER);
#endif
}

void BluetoothManager::sendNeutral() {
    // Hängt keine Tasten fest (z. B. nach Verbindungsabbruch/Reconnect)
    _keyboard.releaseAll();
}

void BluetoothManager::setBatteryPercent(uint8_t percent) {
    // Battery Level Characteristic (0x2A19): setValue + Notify.
    // Die Notification wird nur aktiv, wenn der Central (Windows) das
    // CCCD subscriptions hat; Reads liefern den aktuellen Wert jederzeit.
    _keyboard.setBatteryLevel(percent);
}

void BluetoothManager::enterPairingMode() {
    // Frische Kopplung erzwingen: zuerst den ggf. veralteten Bond-Key löschen
    // (siehe forgetStoredBond), sonst scheitert die neue Kopplung am
    // Nichtübereinstimmen der Bond-Keys beider Seiten.
    forgetStoredBond();

    if (!isConnected()) {
        // Advertising läuft bereits -> Gerät ist für neue Kopplungen sichtbar.
        return;
    }
    // Bestehende Verbindung kontrolliert trennen, damit eine neue Kopplung
    // (z. B. mit einem anderen Computer) zustande kommt. Vorhandene Bonds
    // bleiben im NVS erhalten und werden nicht gelöscht.
    if (_keyboard._peerValid) {
        esp_ble_gap_disconnect(_keyboard._peerAddr);
    }
    // Fallback: falls die Adresse unbekannt sein sollte, trennt der Stack
    // die Verbindung spätestens beim nächsten Eingriff; das Advertising
    // startet die Bibliothek nach dem Trennen automatisch neu.
}

void BluetoothManager::exitPairingMode() {
    // Nach Erfolg oder Timeout: normaler Verbindungsmodus.
    // - Bei bestehender Verbindung: nichts zu tun (Advertising ist aus).
    // - Ohne Verbindung: läuft das Advertising der Bibliothek bereits.
    // Ein sicheres Neustarten des Advertising nur, wenn kein Verbindungsaufbau
    // erkennbar ist:
    if (!isConnected()) {
        // Die Bibliothek startet das Advertising bei Disconnect bereits selbst.
        // Hier nur protokollieren – kein doble Start, um Kollision zu vermeiden.
    }
}

void BluetoothManager::forgetStoredBond() {
    nvs_handle_t h;
    if (nvs_open("pedalcfg", NVS_READONLY, &h) != ESP_OK) {
        return; // Nie eine Verbindung gehabt -> nichts zu löschen
    }
    uint8_t addr[6] = {0};
    size_t len = sizeof(addr);
    esp_err_t err = nvs_get_blob(h, "peer", addr, &len);
    nvs_close(h);
    if (err != ESP_OK || len != 6) {
        return;
    }
    dbg("Lösche alten Bond-Key für %02X:%02X:%02X:%02X:%02X:%02X (frische Kopplung)\n",
        addr[0], addr[1], addr[2], addr[3], addr[4], addr[5]);
    esp_err_t r = esp_ble_remove_bond_device(addr);
    if (r != ESP_OK) {
        dbg("Bond-Löschen fehlgeschlagen (%d)\n", (int)r);
    }
}

void BluetoothManager::logStatus(const char* what) {
    Serial.printf("[BLE] %s – connected: %d\n", what, isConnected() ? 1 : 0);
}

// ----- KeyConfig: Taste zur Laufzeit ändern -----

bool BluetoothManager::setPttKey(uint8_t usage) {
    if (usage < 0x04 || usage > 0x77) {
        return false;   // ausserhalb des im HID-Descriptor deklarierten Bereichs
    }
    _pttUsage = usage;
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, KEYCFG_NVS_KEY, usage);
        nvs_commit(h);
        nvs_close(h);
    }
    if (_keyCfgChar != nullptr) {
        _keyCfgChar->setValue(std::string(usageToKeyString(_pttUsage).c_str()));
    }
    return true;
}

String BluetoothManager::usageToKeyString(uint8_t usage) {
    if (usage >= 0x3A && usage <= 0x45) {
        return "F" + String(usage - 0x39);            // F1..F12
    }
    if (usage >= 0x68 && usage <= 0x73) {
        return "F" + String(usage - 0x5B);            // F13..F24
    }
    return "Usage 0x" + String(usage, HEX);
}

bool BluetoothManager::parseKeyString(const String& in, uint8_t& usage) {
    String s = in;
    s.trim();
    s.toUpperCase();
    if (s.length() == 0) {
        return false;
    }
    if (s.startsWith("F") && s.length() <= 3) {
        const int n = s.substring(1).toInt();
        if (n >= 1 && n <= 12) {
            usage = (uint8_t)(0x39 + n);              // F1..F12 -> 0x3A..0x45
            return true;
        }
        if (n >= 13 && n <= 24) {
            usage = (uint8_t)(0x5B + n);              // F13..F24 -> 0x68..0x73
            return true;
        }
        return false;
    }
    char* end = nullptr;
    long v;
    if (s.startsWith("0X")) {
        v = strtol(s.c_str() + 2, &end, 16);
    } else {
        v = strtol(s.c_str(), &end, 10);
    }
    if (end != nullptr && *end == '\0' && v >= 0x04 && v <= 0x77) {
        usage = (uint8_t)v;
        return true;
    }
    return false;
}

void BluetoothManager::setupKeyConfig() {
    BLEServer* srv = _keyboard.getServer();
    if (srv == nullptr) {
        dbg("KeyConfig: BLE-Server fehlt – Konfigurationsschnittstelle nicht angelegt.\n");
        return;
    }
    BLEService* svc = srv->createService(BLEUUID((uint16_t)KEYCFG_SERVICE_UUID));
    _keyCfgChar = svc->createCharacteristic(
        (uint16_t)KEYCFG_CHAR_UUID,
        BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_WRITE);
    _keyCfgChar->setCallbacks(new KeyConfigCallbacks(this));
    _keyCfgChar->setValue(std::string(usageToKeyString(_pttUsage).c_str()));
    svc->start();
    dbg("KeyConfig aktiv: Service 0x%04X, Charakteristik 0x%04X (Read/Write), "
        "aktive Taste: %s.\n",
        (unsigned)KEYCFG_SERVICE_UUID, (unsigned)KEYCFG_CHAR_UUID,
        usageToKeyString(_pttUsage).c_str());
}