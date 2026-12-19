#include "BatteryManager.h"
#include "DebugLog.h"

// MAX17048 Register (kompatibel zu Adafruit_MAX1704X)
static const uint8_t REG_VCELL   = 0x02;  // Zellspannung, 16 Bit, 1.25 mV/LSB
static const uint8_t REG_SOC     = 0x04;  // Ladezustand, 16 Bit, Wert/256 = %
static const uint8_t REG_VERSION = 0x08;  // IC-Version (Plausibilitätscheck)
static const uint8_t REG_STATUS  = 0x1A;  // Alert/Status

void BatteryManager::begin() {
    Wire.begin(PIN_SDA, PIN_SCL);
    // Kurzer Erstversuch, damit der Status früh bekannt ist
    _lastReadMs = 0;

    // Diagnose: I²C-Bus nach dem Akkusensor durchsuchen. Zeigt, ob überhaupt
    // ein Bauteil auf 0x36 antwortet (Verdrahtung/Supply) oder ob der Bus leer
    // ist (SDA/SCL vertauscht, kein Kontakt, Sensor defekt). Ändert nichts am
    // laufenden Betrieb – reine Boot-Diagnose.
    dbg("I²C-Scan (SDA=%d, SCL=%d): ", PIN_SDA, PIN_SCL);
    int found = 0;
    for (uint8_t addr = 0x03; addr <= 0x77; addr++) {
        Wire.beginTransmission(addr);
        if (Wire.endTransmission() == 0) {
            dbg("%02X ", addr);
            found++;
        }
    }
    if (found == 0) {
        dbg("(keiner)");
    }
    dbg("\n");

    // Diagnose: schrittweiser Leseversuch von VCELL, um zu zeigen, WO es
    // scheitert: Adress-Phase (endTransmission), Repeat-Start oder
    // Datenphase (requestFrom). Bei Fehler zweiter Versuch mit 50 kHz.
    Wire.beginTransmission(MAX17048_ADDR);
    Wire.write(REG_VCELL);
    const int e1 = Wire.endTransmission(false);      // 0 = Repeat-Start ok
    const int n1 = Wire.requestFrom((int)MAX17048_ADDR, 2);
    const uint8_t b0 = (n1 >= 1) ? Wire.read() : 0xFF;
    const uint8_t b1 = (n1 >= 2) ? Wire.read() : 0xFF;
    dbg("VCELL-Diag 100kHz: endTrans=%d, reqFrom=%d, Bytes=%02X %02X\n",
        e1, n1, b0, b1);
    if (n1 < 2) {
        Wire.setClock(50000);
        Wire.beginTransmission(MAX17048_ADDR);
        Wire.write(REG_VCELL);
        const int e2 = Wire.endTransmission(false);
        const int n2 = Wire.requestFrom((int)MAX17048_ADDR, 2);
        const uint8_t c0 = (n2 >= 1) ? Wire.read() : 0xFF;
        const uint8_t c1 = (n2 >= 2) ? Wire.read() : 0xFF;
        dbg("VCELL-Diag  50kHz: endTrans=%d, reqFrom=%d, Bytes=%02X %02X\n",
            e2, n2, c0, c1);
    }
}

bool BatteryManager::readRegister8(uint8_t reg, uint8_t& value) {
    Wire.beginTransmission(MAX17048_ADDR);
    Wire.write(reg);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom((int)MAX17048_ADDR, 1) != 1) return false;
    value = (uint8_t)Wire.read();
    return true;
}

bool BatteryManager::readRegister16(uint8_t reg, uint16_t& value) {
    Wire.beginTransmission(MAX17048_ADDR);
    Wire.write(reg);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom((int)MAX17048_ADDR, 2) != 2) return false;
    uint8_t msb = (uint8_t)Wire.read();
    uint8_t lsb = (uint8_t)Wire.read();
    value = ((uint16_t)msb << 8) | lsb;
    return true;
}

bool BatteryManager::update(uint32_t now) {
    // Erster Aufruf misst sofort, danach im 60-s-Raster
    if (_initialized && (now - _lastReadMs) < BATTERY_UPDATE_INTERVAL_MS) {
        return false;
    }
    _initialized = true;
    _lastReadMs = now;

    uint16_t vcell = 0, soc = 0;
    uint8_t version = 0;

    bool okVersion = readRegister8(REG_VERSION, version);
    bool okVcell   = readRegister16(REG_VCELL, vcell);
    bool okSoc     = readRegister16(REG_SOC, soc);
    readRegister8(REG_STATUS, _statusReg);   // nur Diagnose, Fehler hier ignorieren

    if (!okVersion || !okVcell || !okSoc) {
        dbg("Akku-Diag: I²C-Lesefehler (version=%d vcell=%d soc=%d, STATUS=0x%02X)\n",
            (int)okVersion, (int)okVcell, (int)okSoc, _statusReg);
        _consecutiveErrors++;
        _status = (_consecutiveErrors >= 3)
                      ? BatterySensorStatus::NOT_DETECTED
                      : BatterySensorStatus::READ_ERROR;
        _haveReading = false;
        _volts = NAN;
        _percent = -1;
        return false;
    }
    _consecutiveErrors = 0;
    _status = BatterySensorStatus::OK;

    const float volts = ((float)vcell * 1.25f) / 1000.0f;   // 1.25 mV/LSB
    const float socPct = (float)soc / 256.0f;

    // Plausibilitaet: SOC ist der massgebliche Wert (das BLE-Battery-Service
    // sendet nur die Prozent). VCELL ist nur Zusatzinfo – manche MAX17048-
    // Klone liefern hier ein abweichendes Format; ein unplausibler VCELL-Wert
    // darf einen gueltigen SOC-Messwert nicht verwerfen.
    const float mv = volts * 1000.0f;
    const bool socPlausible = (socPct >= 0.0f) && (socPct <= 100.0f);
    const bool vcellPlausible =
        (mv >= BATTERY_VALID_MIN_MV) && (mv <= BATTERY_VALID_MAX_MV);

    if (!socPlausible) {
        dbg("Akku-Diag: SOC unplausibel (version=0x%02X, VCELL=0x%04X -> %.0f mV, "
            "SOC=0x%04X -> %.1f %%)\n",
            version, vcell, mv, soc, socPct);
        _haveReading = false;
        _status = BatterySensorStatus::READ_ERROR;
        _volts = NAN;
        _percent = -1;
        return false;
    }

    if (!vcellPlausible) {
        static bool vcellFormatWarned = false;
        if (!vcellFormatWarned) {
            vcellFormatWarned = true;
            dbg("Akku-Hinweis: VCELL-Format unerwartet (0x%04X -> %.0f mV); "
                "Spannung wird nicht uebertragen, SOC (%.1f %%) geht trotzdem.\n",
                vcell, mv, socPct);
        }
    }

    _volts = vcellPlausible ? volts : NAN;
    _percent = (int)lroundf(socPct);
    if (_percent > 100) _percent = 100;
    _haveReading = true;
    return true;
}

BatterySensorStatus BatteryManager::sensorStatus() const {
    return _status;
}

bool BatteryManager::hasValidReading() const {
    return _haveReading;
}

float BatteryManager::voltageVolts() const {
    return _volts;
}

int BatteryManager::percent() const {
    return _percent;
}

uint8_t BatteryManager::lastStatusRegister() const {
    return _statusReg;
}