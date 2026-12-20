#include "SettingsManager.h"
#include "DebugLog.h"
#include "nvs_flash.h"

void SettingsManager::ensureNvsInit() {
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        dbg("NVS wird neu initialisiert (err=%d).\n", (int)err);
        nvs_flash_erase();
        nvs_flash_init();
    }
}

String SettingsManager::readString(uint32_t handle, const char* key) {
    size_t len = 0;
    esp_err_t err = nvs_get_str((nvs_handle_t)handle, key, nullptr, &len);
    if (err != ESP_OK || len <= 1) {
        return "";
    }
    char buf[129];
    if (len > sizeof(buf)) {
        return "";
    }
    if (nvs_get_str((nvs_handle_t)handle, key, buf, &len) == ESP_OK) {
        return String(buf);
    }
    return "";
}

void SettingsManager::begin() {
    ensureNvsInit();

    _deepSleepEnabled    = (ENABLE_DEEP_SLEEP != 0);
    _deepSleepTimeoutSec = INACTIVITY_TIMEOUT_MS / 1000UL;
    _wifiSsid            = "";
    _wifiPass            = "";

    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &h) == ESP_OK) {
        uint8_t dsEn = 0;
        if (nvs_get_u8(h, NVS_KEY_DEEPSLEEP_EN, &dsEn) == ESP_OK) {
            _deepSleepEnabled = (dsEn != 0);
        }

        uint32_t dsSec = 0;
        if (nvs_get_u32(h, NVS_KEY_DEEPSLEEP_SEC, &dsSec) == ESP_OK &&
            dsSec >= DEEPSLEEP_MIN_SEC && dsSec <= DEEPSLEEP_MAX_SEC) {
            _deepSleepTimeoutSec = dsSec;
        }

        _wifiSsid = readString((uint32_t)h, NVS_KEY_WIFI_SSID);
        _wifiPass = readString((uint32_t)h, NVS_KEY_WIFI_PASS);
        nvs_close(h);
    }

    dbg("Settings geladen: DeepSleep=%s, Timeout=%lu s, WLAN-SSID=%s\n",
        _deepSleepEnabled ? "AN" : "AUS",
        (unsigned long)_deepSleepTimeoutSec,
        _wifiSsid.length() > 0 ? _wifiSsid.c_str() : "(nicht gesetzt -> AP)");
}

void SettingsManager::setDeepSleepEnabled(bool en) {
    _deepSleepEnabled = en;
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u8(h, NVS_KEY_DEEPSLEEP_EN, en ? 1 : 0);
        nvs_commit(h);
        nvs_close(h);
    }
    dbg("Settings: DeepSleep = %s (NVS gespeichert).\n", en ? "AN" : "AUS");
}

bool SettingsManager::setDeepSleepTimeoutSec(uint32_t sec) {
    if (sec < DEEPSLEEP_MIN_SEC || sec > DEEPSLEEP_MAX_SEC) {
        return false;
    }
    _deepSleepTimeoutSec = sec;
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_u32(h, NVS_KEY_DEEPSLEEP_SEC, sec);
        nvs_commit(h);
        nvs_close(h);
    }
    dbg("Settings: DeepSleep-Timeout = %lu s (NVS gespeichert).\n", (unsigned long)sec);
    return true;
}

void SettingsManager::setWifiCredentials(const String& ssid, const String& pass) {
    _wifiSsid = ssid;
    _wifiPass = pass;
    _wifiSsid.trim();
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_str(h, NVS_KEY_WIFI_SSID, _wifiSsid.c_str());
        nvs_set_str(h, NVS_KEY_WIFI_PASS, _wifiPass.c_str());
        nvs_commit(h);
        nvs_close(h);
    }
    dbg("Settings: WLAN-SSID = '%s' (NVS gespeichert).\n",
        _wifiSsid.length() > 0 ? _wifiSsid.c_str() : "(leer)");
}

void SettingsManager::clearWifiCredentials() {
    _wifiSsid = "";
    _wifiPass = "";
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h) == ESP_OK) {
        nvs_erase_key(h, NVS_KEY_WIFI_SSID);
        nvs_erase_key(h, NVS_KEY_WIFI_PASS);
        nvs_commit(h);
        nvs_close(h);
    }
    dbg("Settings: WLAN-Zugangsdaten geloescht (-> AP-Modus).\n");
}
