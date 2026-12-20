/*
 * WifiWebManager – temporäres WLAN (erste 5 Min nach Kaltstart),
 * Konfigurations-Web-UI und WiFi-OTA (Web-Upload + ArduinoOTA).
 *
 * Nicht-blockierend: BLE und die 3-s-Pairing-Geste laufen jederzeit weiter.
 */
#pragma once

#include <Arduino.h>
#include <WebServer.h>
#include "config.h"

class SettingsManager;
class BluetoothManager;
class BatteryManager;

class WifiWebManager {
public:
    WifiWebManager();

    // Startet WLAN nur bei Kaltstart (in main.cpp prüfen).
    void begin(SettingsManager& settings,
               BluetoothManager& bluetooth,
               BatteryManager& battery,
               uint32_t now);

    // Regelmäßig in loop() aufrufen.
    void update(uint32_t now);

    // Beendet WebServer, mDNS, OTA und schaltet WLAN komplett aus.
    void stop();

    bool isActive() const { return _active; }
    bool otaInProgress() const { return _otaInProgress; }

    // Einmal-Flanke: true genau einmal, nachdem WLAN abgeschaltet wurde
    // (damit main.cpp lastActivityMs zurücksetzt).
    bool takeJustStopped();

private:
    enum class WifiPhase {
        OFF,
        STA_CONNECTING,
        STA_ACTIVE,
        AP_ACTIVE
    };

    SettingsManager*  _settings  = nullptr;
    BluetoothManager* _bluetooth = nullptr;
    BatteryManager*   _battery   = nullptr;
    WebServer         _server;

    WifiPhase _phase           = WifiPhase::OFF;
    bool      _active          = false;
    bool      _servicesStarted = false;
    bool      _mdnsStarted     = false;
    bool      _otaInProgress   = false;
    bool      _justStopped     = false;
    bool      _rebootPending   = false;
    bool      _stopPending     = false;
    bool      _otaSuccess      = false;
    String    _otaError;

    uint32_t _startMs         = 0;
    uint32_t _staAttemptMs    = 0;
    uint32_t _rebootAtMs      = 0;
    uint32_t _stopAtMs        = 0;

    void startSta();
    void startAp();
    void startServices();
    void setupRoutes();
    void setupArduinoOta();

    void handleRoot();
    void handleSave();
    void handleWifiSave();
    void handleWifiOff();
    void handleReboot();
    void handleStatusJson();
    void handleUpdateFinished();
    void handleUpdateUpload();

    uint32_t remainingSec(uint32_t now) const;
    String currentIpString() const;
    static String htmlEscape(const String& s);
    void sendRedirectWithMsg(const String& msg, bool isError = false);
};
