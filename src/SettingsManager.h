/*
 * SettingsManager – persistente Einstellungen im NVS (Namespace NVS_NAMESPACE)
 *
 * Verwaltet:
 *   - Deep Sleep ein/aus (ds_en)
 *   - Deep Sleep Timeout in Sekunden (ds_sec)
 *   - WLAN-Zugangsdaten für STA-Modus (wifi_ssid, wifi_pass)
 */
#pragma once

#include <Arduino.h>
#include "config.h"

class SettingsManager {
public:
    void begin();

    bool deepSleepEnabled() const { return _deepSleepEnabled; }
    void setDeepSleepEnabled(bool en);

    uint32_t deepSleepTimeoutSec() const { return _deepSleepTimeoutSec; }
    uint32_t deepSleepTimeoutMs() const { return _deepSleepTimeoutSec * 1000UL; }
    bool setDeepSleepTimeoutSec(uint32_t sec);

    const String& wifiSsid() const { return _wifiSsid; }
    const String& wifiPass() const { return _wifiPass; }
    void setWifiCredentials(const String& ssid, const String& pass);
    void clearWifiCredentials();

private:
    bool     _deepSleepEnabled    = (ENABLE_DEEP_SLEEP != 0);
    uint32_t _deepSleepTimeoutSec = INACTIVITY_TIMEOUT_MS / 1000UL;
    String   _wifiSsid;
    String   _wifiPass;

    static void ensureNvsInit();
    static String readString(uint32_t handle, const char* key);
};
