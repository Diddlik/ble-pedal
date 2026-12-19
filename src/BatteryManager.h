/*
 * BatteryManager – MAX17048 Akkusensor über I²C (SDA=GPIO8, SCL=GPIO9)
 *
 * - Liest Zellspannung (VCELL-Register 0x02, 1.25 mV/LSB) und
 *   Ladezustand (SOC-Register 0x04, Wert/256 = Prozent).
 * - Misst im Intervall BATTERY_UPDATE_INTERVAL_MS, nie blockierend.
 * - Ein Sensorfehler darf die PTT-Funktion nicht beeinträchtigen: bei
 *   I²C-Fehler oder unplausiblen Messwerten wird KEIN gültiger Wert
 *   bereitgestellt (hasValidReading() == false) und nichts übertragen.
 */
#pragma once

#include <Arduino.h>
#include <Wire.h>
#include "config.h"

enum class BatterySensorStatus {
    UNKNOWN,        // noch nicht gelesen
    OK,             // Sensor antwortet, letzte Messung gültig
    NOT_DETECTED,   // kein I²C-ACK auf 0x36
    READ_ERROR      // ACK, aber Fehler bei der Registerschrift
};

class BatteryManager {
public:
    void begin();

    // Regelmäßig aufrufen. Liefert true, wenn gerade eine neue gültige
    // Messung vorliegt (dann Werte übernehmen/übertragen).
    bool update(uint32_t now);

    BatterySensorStatus sensorStatus() const;
    bool hasValidReading() const;
    float voltageVolts() const;    // NaN, wenn ungültig
    int   percent() const;         // -1, wenn ungültig
    uint8_t lastStatusRegister() const;  // MAX17048 STATUS-Register (Diagnose)

private:
    bool readRegister16(uint8_t reg, uint16_t& value);
    bool readRegister8(uint8_t reg, uint8_t& value);

    uint32_t _lastReadMs = 0;
    bool _initialized = false;
    bool _haveReading = false;
    BatterySensorStatus _status = BatterySensorStatus::UNKNOWN;
    float _volts = NAN;
    int _percent = -1;
    uint8_t _statusReg = 0;
    uint8_t _consecutiveErrors = 0;
};