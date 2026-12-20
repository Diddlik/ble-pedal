#include "WifiWebManager.h"
#include "SettingsManager.h"
#include "BluetoothManager.h"
#include "BatteryManager.h"
#include "PowerManager.h"
#include "DebugLog.h"

#include <WiFi.h>
#include <ESPmDNS.h>
#include <ArduinoOTA.h>
#include <Update.h>

static const char PAGE_HEAD[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="de">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>PTT Bluetooth Pedal</title>
<style>
  :root{--bg:#111827;--card:#1f2937;--border:#374151;--txt:#f3f4f6;--muted:#9ca3af;--acc:#3b82f6;--acc-h:#2563eb;--ok:#10b981;--err:#ef4444;--warn:#f59e0b}
  *{box-sizing:border-box}
  body{margin:0;font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif;background:var(--bg);color:var(--txt);padding:16px}
  .wrap{max-width:640px;margin:0 auto}
  h1{font-size:1.35rem;margin:0 0 4px}
  .sub{color:var(--muted);font-size:.88rem;margin-bottom:16px}
  .card{background:var(--card);border:1px solid var(--border);border-radius:10px;padding:16px;margin-bottom:14px}
  .card h2{font-size:1.05rem;margin:0 0 12px;color:#fff}
  .grid{display:grid;grid-template-columns:1fr 1fr;gap:8px 12px;font-size:.9rem}
  .lbl{color:var(--muted)}
  .val{font-weight:600;word-break:break-word}
  .msg{padding:10px 12px;border-radius:8px;margin-bottom:14px;font-size:.9rem}
  .msg.ok{background:#064e3b;border:1px solid var(--ok);color:#d1fae5}
  .msg.err{background:#7f1d1d;border:1px solid var(--err);color:#fee2e2}
  label{display:block;font-size:.88rem;color:var(--muted);margin:10px 0 4px}
  input[type=text],input[type=password],input[type=number],select{
    width:100%;padding:9px 10px;border-radius:6px;border:1px solid var(--border);
    background:#111827;color:var(--txt);font-size:.95rem
  }
  .chk{display:flex;align-items:center;gap:8px;margin:12px 0 6px;color:var(--txt);cursor:pointer}
  .chk input{width:18px;height:18px;accent-color:var(--acc)}
  button,.btn{
    display:inline-block;margin-top:12px;padding:9px 16px;border:none;border-radius:6px;
    background:var(--acc);color:#fff;font-size:.92rem;font-weight:600;cursor:pointer
  }
  button:hover{background:var(--acc-h)}
  button.sec{background:#374151}
  button.sec:hover{background:#4b5563}
  button.danger{background:#991b1b}
  button.danger:hover{background:#b91c1c}
  .row-btn{display:flex;gap:10px;flex-wrap:wrap}
  .row-btn form{margin:0}
  .hint{font-size:.8rem;color:var(--muted);margin-top:6px}
  .prog{display:none;margin-top:10px;background:#111827;border:1px solid var(--border);border-radius:6px;overflow:hidden;height:22px}
  .bar{height:100%;width:0%;background:var(--ok);color:#000;font-size:.78rem;font-weight:700;text-align:center;line-height:22px;transition:width .1s}
</style>
</head>
<body>
<div class="wrap">
  <h1>PTT Bluetooth Pedal</h1>
  <div class="sub">Einstellungen &amp; WiFi-OTA (nur in den ersten 5 Min. nach dem Einschalten aktiv)</div>
)HTML";

static const char PAGE_FOOT[] PROGMEM = R"HTML(
</div>
<script>
(function(){
  var f = document.getElementById('otaForm');
  if(!f) return;
  f.addEventListener('submit', function(e){
    e.preventDefault();
    var file = document.getElementById('otaFile').files[0];
    if(!file){ alert('Bitte eine .bin-Datei auswählen.'); return; }
    var btn = document.getElementById('otaBtn');
    var prog = document.getElementById('otaProg');
    var bar = document.getElementById('otaBar');
    var st = document.getElementById('otaStatus');
    btn.disabled = true;
    prog.style.display = 'block';
    st.textContent = 'Upload läuft...';
    var fd = new FormData();
    fd.append('firmware', file);
    var xhr = new XMLHttpRequest();
    xhr.open('POST', '/update', true);
    xhr.upload.onprogress = function(ev){
      if(ev.lengthComputable){
        var p = Math.round((ev.loaded / ev.total) * 100);
        bar.style.width = p + '%';
        bar.textContent = p + '%';
      }
    };
    xhr.onload = function(){
      if(xhr.status === 200){
        bar.style.width = '100%';
        bar.textContent = '100%';
        st.textContent = 'Update erfolgreich! Gerät startet neu...';
        setTimeout(function(){ location.href = '/'; }, 8000);
      } else {
        st.textContent = 'Fehler: ' + (xhr.responseText || xhr.status);
        btn.disabled = false;
      }
    };
    xhr.onerror = function(){
      st.textContent = 'Verbindungsfehler beim Upload.';
      btn.disabled = false;
    };
    xhr.send(fd);
  });
})();
</script>
</body>
</html>
)HTML";

WifiWebManager::WifiWebManager() : _server(80) {}

void WifiWebManager::begin(SettingsManager& settings,
                           BluetoothManager& bluetooth,
                           BatteryManager& battery,
                           uint32_t now) {
    _settings  = &settings;
    _bluetooth = &bluetooth;
    _battery   = &battery;
    _startMs   = now;
    _active    = true;
    _servicesStarted = false;
    _mdnsStarted     = false;
    _otaInProgress   = false;
    _justStopped     = false;
    _rebootPending   = false;
    _stopPending     = false;

    if (_settings->wifiSsid().length() > 0) {
        startSta();
    } else {
        startAp();
    }
}

void WifiWebManager::startSta() {
    _phase = WifiPhase::STA_CONNECTING;
    _staAttemptMs = millis();

    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
    WiFi.setHostname(WIFI_HOSTNAME);
    WiFi.begin(_settings->wifiSsid().c_str(), _settings->wifiPass().c_str());
    WiFi.setTxPower(WIFI_TX_POWER);

    dbg("WLAN: Verbinde mit SSID \"%s\" (Timeout %d s)...\n",
        _settings->wifiSsid().c_str(), (int)(WIFI_STA_CONNECT_TIMEOUT_MS / 1000));
}

void WifiWebManager::startAp() {
    WiFi.disconnect(false, false);
    WiFi.persistent(false);
    WiFi.mode(WIFI_AP);
    const bool ok = WiFi.softAP(WIFI_AP_SSID);
    WiFi.setTxPower(WIFI_TX_POWER);
    _phase = WifiPhase::AP_ACTIVE;

    dbg("WLAN AP \"%s\" gestartet (ok=%d), IP: %s\n",
        WIFI_AP_SSID, ok ? 1 : 0, WiFi.softAPIP().toString().c_str());
    startServices();
}

void WifiWebManager::startServices() {
    if (_servicesStarted) {
        return;
    }

    if (!_mdnsStarted) {
        if (MDNS.begin(WIFI_HOSTNAME)) {
            MDNS.addService("http", "tcp", 80);
            _mdnsStarted = true;
            dbg("mDNS aktiv: http://%s.local/\n", WIFI_HOSTNAME);
        } else {
            dbg("mDNS-Start fehlgeschlagen.\n");
        }
    }

    setupRoutes();
    _server.begin();
    setupArduinoOta();
    _servicesStarted = true;

    dbg("Web-UI & OTA aktiv: http://%s/ (ArduinoOTA Port %d, %lu min Laufzeit).\n",
        currentIpString().c_str(), OTA_PORT,
        (unsigned long)(WIFI_ACTIVE_DURATION_MS / 60000UL));
}

void WifiWebManager::setupArduinoOta() {
    ArduinoOTA.setPort(OTA_PORT);
    ArduinoOTA.setHostname(WIFI_HOSTNAME);

    ArduinoOTA.onStart([this]() {
        _otaInProgress = true;
        dbg("ArduinoOTA: Update gestartet...\n");
    });
    ArduinoOTA.onEnd([this]() {
        _otaInProgress = false;
        dbg("ArduinoOTA: Update fertig, Neustart...\n");
    });
    ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
        static int lastPct = -1;
        const int pct = (total > 0) ? (int)((progress * 100U) / total) : 0;
        if (pct / 20 != lastPct / 20 || pct == 100) {
            lastPct = pct;
            dbg("ArduinoOTA: %d %%\n", pct);
        }
    });
    ArduinoOTA.onError([this](ota_error_t error) {
        _otaInProgress = false;
        dbg("ArduinoOTA-Fehler [%u]\n", (unsigned)error);
    });
    ArduinoOTA.begin();
}

void WifiWebManager::setupRoutes() {
    _server.on("/", HTTP_GET, [this]() { handleRoot(); });
    _server.on("/save", HTTP_POST, [this]() { handleSave(); });
    _server.on("/wifi", HTTP_POST, [this]() { handleWifiSave(); });
    _server.on("/wifi-off", HTTP_POST, [this]() { handleWifiOff(); });
    _server.on("/reboot", HTTP_POST, [this]() { handleReboot(); });
    _server.on("/api/status", HTTP_GET, [this]() { handleStatusJson(); });
    _server.on(
        "/update", HTTP_POST,
        [this]() { handleUpdateFinished(); },
        [this]() { handleUpdateUpload(); });
    _server.onNotFound([this]() {
        _server.sendHeader("Location", "/");
        _server.send(302, "text/plain", "");
    });
}

void WifiWebManager::update(uint32_t now) {
    if (!_active) {
        return;
    }

    // Verzögerter Neustart (z. B. nach Web-OTA oder WLAN-Änderung)
    if (_rebootPending && (int32_t)(now - _rebootAtMs) >= 0) {
        dbg("Neustart...\n");
        Serial.flush();
        delay(50);
        ESP.restart();
    }

    // Verzögertes Abschalten (damit HTTP-Antwort noch gesendet wird)
    if (_stopPending && (int32_t)(now - _stopAtMs) >= 0) {
        stop();
        return;
    }

    // STA-Verbindungsaufbau pollen (nicht-blockierend)
    if (_phase == WifiPhase::STA_CONNECTING) {
        if (WiFi.status() == WL_CONNECTED) {
            _phase = WifiPhase::STA_ACTIVE;
            dbg("WLAN verbunden! IP: %s (SSID: \"%s\", RSSI: %d dBm)\n",
                WiFi.localIP().toString().c_str(),
                _settings->wifiSsid().c_str(),
                WiFi.RSSI());
            startServices();
        } else if ((now - _staAttemptMs) >= WIFI_STA_CONNECT_TIMEOUT_MS) {
            dbg("WLAN-STA Timeout -> Fallback auf AP \"%s\".\n", WIFI_AP_SSID);
            startAp();
        }
    }

    if (_servicesStarted) {
        _server.handleClient();
        ArduinoOTA.handle();
    }

    // Nach WIFI_ACTIVE_DURATION_MS automatisch abschalten (außer OTA läuft)
    if (!_otaInProgress && !_rebootPending &&
        (now - _startMs) >= WIFI_ACTIVE_DURATION_MS) {
        dbg("WLAN-Fenster (%lu min) abgelaufen -> schalte WLAN aus.\n",
            (unsigned long)(WIFI_ACTIVE_DURATION_MS / 60000UL));
        stop();
    }
}

void WifiWebManager::stop() {
    if (!_active) {
        return;
    }
    if (_servicesStarted) {
        _server.stop();
        _servicesStarted = false;
    }
    if (_mdnsStarted) {
        MDNS.end();
        _mdnsStarted = false;
    }
    WiFi.softAPdisconnect(true);
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);

    _phase = WifiPhase::OFF;
    _active = false;
    _otaInProgress = false;
    _stopPending = false;
    _justStopped = true;

    dbg("WLAN ausgeschaltet. Freier Heap: %u Bytes\n",
        (unsigned)ESP.getFreeHeap());
}

bool WifiWebManager::takeJustStopped() {
    const bool v = _justStopped;
    _justStopped = false;
    return v;
}

uint32_t WifiWebManager::remainingSec(uint32_t now) const {
    if (!_active) {
        return 0;
    }
    const uint32_t elapsed = now - _startMs;
    if (elapsed >= WIFI_ACTIVE_DURATION_MS) {
        return 0;
    }
    return (WIFI_ACTIVE_DURATION_MS - elapsed) / 1000UL;
}

String WifiWebManager::currentIpString() const {
    if (_phase == WifiPhase::STA_ACTIVE) {
        return WiFi.localIP().toString();
    }
    if (_phase == WifiPhase::AP_ACTIVE) {
        return WiFi.softAPIP().toString();
    }
    return "-";
}

String WifiWebManager::htmlEscape(const String& s) {
    String out;
    out.reserve(s.length());
    for (size_t i = 0; i < s.length(); i++) {
        const char c = s[i];
        switch (c) {
            case '&':  out += "&amp;";  break;
            case '<':  out += "&lt;";   break;
            case '>':  out += "&gt;";   break;
            case '"':  out += "&quot;"; break;
            case '\'': out += "&#39;";  break;
            default:   out += c;        break;
        }
    }
    return out;
}

void WifiWebManager::sendRedirectWithMsg(const String& msg, bool isError) {
    String url = "/?msg=";
    // Minimal URL-encoding for spaces and umlauts passed via simple ASCII query
    for (size_t i = 0; i < msg.length(); i++) {
        const char c = msg[i];
        if (c == ' ') {
            url += '+';
        } else if (isalnum((unsigned char)c) || c == '-' || c == '_' || c == '.' || c == ':') {
            url += c;
        } else {
            char hex[4];
            snprintf(hex, sizeof(hex), "%%%02X", (unsigned char)c);
            url += hex;
        }
    }
    if (isError) {
        url += "&err=1";
    }
    _server.sendHeader("Location", url);
    _server.send(303, "text/plain", msg);
}

void WifiWebManager::handleRoot() {
    const uint32_t now = millis();
    const uint32_t rem = remainingSec(now);
    const uint32_t remMin = rem / 60;
    const uint32_t remSec = rem % 60;

    String html;
    html.reserve(4600);
    html += FPSTR(PAGE_HEAD);

    if (_server.hasArg("msg")) {
        const bool isErr = _server.hasArg("err");
        html += "<div class=\"msg ";
        html += isErr ? "err" : "ok";
        html += "\">";
        html += htmlEscape(_server.arg("msg"));
        html += "</div>";
    }

    // --- Status Card ---
    html += "<div class=\"card\"><h2>Status</h2><div class=\"grid\">";
    html += "<div class=\"lbl\">WLAN-Modus</div><div class=\"val\">";
    html += (_phase == WifiPhase::STA_ACTIVE) ? ("STA (" + htmlEscape(_settings->wifiSsid()) + ")")
                                              : ("AP (" WIFI_AP_SSID ")");
    html += "</div>";
    html += "<div class=\"lbl\">IP-Adresse</div><div class=\"val\">" + currentIpString() + "</div>";
    html += "<div class=\"lbl\">mDNS / Hostname</div><div class=\"val\">" WIFI_HOSTNAME ".local</div>";
    html += "<div class=\"lbl\">WLAN verbleibend</div><div class=\"val\">";
    char remBuf[16];
    snprintf(remBuf, sizeof(remBuf), "%lu:%02lu min", (unsigned long)remMin, (unsigned long)remSec);
    html += remBuf;
    html += "</div>";
    html += "<div class=\"lbl\">BLE</div><div class=\"val\">";
    html += _bluetooth->isConnected() ? "Verbunden" : "Wartet auf Verbindung";
    html += "</div>";
    html += "<div class=\"lbl\">Akku</div><div class=\"val\">";
    if (_battery->hasValidReading()) {
        html += String(_battery->percent()) + " %";
        const float v = _battery->voltageVolts();
        if (!isnan(v)) {
            html += " (" + String(v, 2) + " V)";
        }
    } else {
        html += "n/v";
    }
    html += "</div>";
    html += "<div class=\"lbl\">Aufwachgrund</div><div class=\"val\">";
    html += PowerManager::wakeupReasonString();
    html += "</div>";
    html += "<div class=\"lbl\">Freier Heap</div><div class=\"val\">";
    html += String(ESP.getFreeHeap()) + " B</div>";
    html += "</div></div>";

    // --- Pedal & Deep Sleep Settings Card ---
    const uint8_t curUsage = _bluetooth->pttUsage();
    String curKeyStr = BluetoothManager::usageToKeyString(curUsage);
    html += "<div class=\"card\"><h2>Pedal &amp; Deep Sleep</h2>";
    html += "<form method=\"POST\" action=\"/save\">";
    html += "<label for=\"ptt_key\">PTT-Taste (F1-F24)</label>";
    html += "<select id=\"ptt_key\" name=\"ptt_key\">";
    for (int f = 1; f <= 24; f++) {
        const String fname = "F" + String(f);
        html += "<option value=\"" + fname + "\"";
        if (fname == curKeyStr) {
            html += " selected";
        }
        html += ">" + fname + "</option>";
    }
    html += "</select>";
    html += "<label for=\"ptt_custom\">Oder benutzerdefiniert (optional, z.B. 0x69 oder 105, Bereich 0x04-0x77)</label>";
    html += "<input type=\"text\" id=\"ptt_custom\" name=\"ptt_custom\" placeholder=\"leer lassen für Auswahl oben\">";

    html += "<label class=\"chk\"><input type=\"checkbox\" name=\"ds_en\" value=\"1\"";
    if (_settings->deepSleepEnabled()) {
        html += " checked";
    }
    html += "> Deep Sleep aktivieren (deaktivieren = Deep Sleep AUS)</label>";

    html += "<label for=\"ds_sec\">Deep Sleep Timeout (Sekunden, 10 - 86400)</label>";
    html += "<input type=\"number\" id=\"ds_sec\" name=\"ds_sec\" min=\"";
    html += String(DEEPSLEEP_MIN_SEC);
    html += "\" max=\"";
    html += String(DEEPSLEEP_MAX_SEC);
    html += "\" value=\"";
    html += String(_settings->deepSleepTimeoutSec());
    html += "\" required>";
    html += "<div class=\"hint\">Aktuell: ";
    html += _settings->deepSleepEnabled() ? "AN" : "AUS";
    html += ", Timeout: " + String(_settings->deepSleepTimeoutSec()) + " s (";
    html += String(_settings->deepSleepTimeoutSec() / 60.0f, 1) + " min)</div>";
    html += "<button type=\"submit\">Einstellungen speichern</button></form></div>";

    // --- OTA Card ---
    html += "<div class=\"card\"><h2>Firmware-Update (WiFi-OTA)</h2>";
    html += "<form id=\"otaForm\" method=\"POST\" action=\"/update\" enctype=\"multipart/form-data\">";
    html += "<label for=\"otaFile\">Firmware-Datei (.pio/build/esp32c3-ptt-pedal/firmware.bin)</label>";
    html += "<input type=\"file\" id=\"otaFile\" name=\"firmware\" accept=\".bin\" required>";
    html += "<div class=\"prog\" id=\"otaProg\"><div class=\"bar\" id=\"otaBar\">0%</div></div>";
    html += "<div class=\"hint\" id=\"otaStatus\">Alternativ via PlatformIO: pio run -e esp32c3-ptt-pedal-ota -t upload</div>";
    html += "<button type=\"submit\" id=\"otaBtn\">Firmware hochladen</button></form></div>";

    // --- WiFi Settings Card ---
    html += "<div class=\"card\"><h2>WLAN-Konfiguration</h2>";
    html += "<form method=\"POST\" action=\"/wifi\">";
    html += "<label for=\"ssid\">WLAN-SSID (leer lassen für eigenen AP \"" WIFI_AP_SSID "\")</label>";
    html += "<input type=\"text\" id=\"ssid\" name=\"ssid\" value=\"";
    html += htmlEscape(_settings->wifiSsid());
    html += "\">";
    html += "<label for=\"pass\">Passwort</label>";
    html += "<input type=\"password\" id=\"pass\" name=\"pass\" placeholder=\"Passwort eingeben\">";
    html += "<div class=\"hint\">Bei Änderung startet das Pedal neu und verbindet sich (Fallback auf AP nach 12 s).</div>";
    html += "<button type=\"submit\">WLAN speichern &amp; neu starten</button></form></div>";

    // --- Actions Card ---
    html += "<div class=\"card\"><h2>Aktionen</h2><div class=\"row-btn\">";
    html += "<form method=\"POST\" action=\"/wifi-off\"><button type=\"submit\" class=\"sec\">WLAN jetzt ausschalten</button></form>";
    html += "<form method=\"POST\" action=\"/reboot\"><button type=\"submit\" class=\"danger\">Neustart</button></form>";
    html += "</div></div>";

    html += FPSTR(PAGE_FOOT);
    _server.send(200, "text/html; charset=utf-8", html);
}

void WifiWebManager::handleSave() {
    String keyInput = _server.arg("ptt_custom");
    keyInput.trim();
    if (keyInput.length() == 0) {
        keyInput = _server.arg("ptt_key");
    }

    uint8_t usage = 0;
    if (!BluetoothManager::parseKeyString(keyInput, usage)) {
        sendRedirectWithMsg("Ungueltige Taste (erwartet F1-F24 oder 0x04-0x77).", true);
        return;
    }

    const bool dsEn = _server.hasArg("ds_en");
    const long dsSec = _server.arg("ds_sec").toInt();
    if (dsSec < (long)DEEPSLEEP_MIN_SEC || dsSec > (long)DEEPSLEEP_MAX_SEC) {
        sendRedirectWithMsg("Timeout muss zwischen 10 und 86400 Sekunden liegen.", true);
        return;
    }

    _bluetooth->setPttKey(usage);
    _settings->setDeepSleepEnabled(dsEn);
    _settings->setDeepSleepTimeoutSec((uint32_t)dsSec);

    dbg("Web-UI: Gespeichert (Taste=%s, DeepSleep=%s, Timeout=%ld s)\n",
        BluetoothManager::usageToKeyString(usage).c_str(),
        dsEn ? "AN" : "AUS",
        dsSec);

    sendRedirectWithMsg("Einstellungen gespeichert.");
}

void WifiWebManager::handleWifiSave() {
    String ssid = _server.arg("ssid");
    ssid.trim();
    const String pass = _server.arg("pass");

    if (ssid.length() == 0) {
        _settings->clearWifiCredentials();
    } else {
        _settings->setWifiCredentials(ssid, pass);
    }

    _server.send(200, "text/html; charset=utf-8",
                 "<!DOCTYPE html><meta charset=\"utf-8\">"
                 "<body style=\"font-family:sans-serif;background:#111827;color:#f3f4f6;padding:24px\">"
                 "<h2>WLAN gespeichert</h2><p>Das Pedal startet neu...</p></body>");
    _rebootPending = true;
    _rebootAtMs = millis() + 800;
}

void WifiWebManager::handleWifiOff() {
    _server.send(200, "text/html; charset=utf-8",
                 "<!DOCTYPE html><meta charset=\"utf-8\">"
                 "<body style=\"font-family:sans-serif;background:#111827;color:#f3f4f6;padding:24px\">"
                 "<h2>WLAN wird ausgeschaltet</h2><p>BLE-Betrieb läuft weiter.</p></body>");
    _stopPending = true;
    _stopAtMs = millis() + 500;
}

void WifiWebManager::handleReboot() {
    _server.send(200, "text/html; charset=utf-8",
                 "<!DOCTYPE html><meta charset=\"utf-8\">"
                 "<body style=\"font-family:sans-serif;background:#111827;color:#f3f4f6;padding:24px\">"
                 "<h2>Neustart...</h2><p>Bitte einige Sekunden warten.</p></body>");
    _rebootPending = true;
    _rebootAtMs = millis() + 500;
}

void WifiWebManager::handleStatusJson() {
    const uint32_t now = millis();
    String json = "{";
    json += "\"wifi_mode\":\"";
    json += (_phase == WifiPhase::STA_ACTIVE) ? "STA" : "AP";
    json += "\",\"ip\":\"" + currentIpString() + "\"";
    json += ",\"hostname\":\"" WIFI_HOSTNAME ".local\"";
    json += ",\"wifi_remaining_s\":" + String(remainingSec(now));
    json += ",\"ble_connected\":";
    json += _bluetooth->isConnected() ? "true" : "false";
    json += ",\"ptt_key\":\"" + BluetoothManager::usageToKeyString(_bluetooth->pttUsage()) + "\"";
    json += ",\"ptt_usage\":" + String(_bluetooth->pttUsage());
    json += ",\"deep_sleep_enabled\":";
    json += _settings->deepSleepEnabled() ? "true" : "false";
    json += ",\"deep_sleep_timeout_s\":" + String(_settings->deepSleepTimeoutSec());
    json += ",\"battery_valid\":";
    json += _battery->hasValidReading() ? "true" : "false";
    json += ",\"battery_percent\":" + String(_battery->percent());
    json += ",\"free_heap\":" + String(ESP.getFreeHeap());
    json += ",\"wakeup_reason\":\"" + String(PowerManager::wakeupReasonString()) + "\"";
    json += "}";
    _server.send(200, "application/json", json);
}

void WifiWebManager::handleUpdateUpload() {
    HTTPUpload& upload = _server.upload();
    if (upload.status == UPLOAD_FILE_START) {
        _otaInProgress = true;
        _otaSuccess = false;
        _otaError = "";
        dbg("Web-OTA: Start \"%s\"\n", upload.filename.c_str());
        if (!Update.begin(UPDATE_SIZE_UNKNOWN)) {
            _otaError = Update.errorString();
            dbg("Web-OTA: Update.begin fehlgeschlagen: %s\n", _otaError.c_str());
        }
    } else if (upload.status == UPLOAD_FILE_WRITE) {
        if (_otaError.length() == 0) {
            if (Update.write(upload.buf, upload.currentSize) != upload.currentSize) {
                _otaError = Update.errorString();
                dbg("Web-OTA: Update.write fehlgeschlagen: %s\n", _otaError.c_str());
            }
        }
    } else if (upload.status == UPLOAD_FILE_END) {
        if (_otaError.length() == 0) {
            if (Update.end(true)) {
                _otaSuccess = true;
                dbg("Web-OTA: Erfolgreich (%u Bytes), Neustart folgt.\n",
                    (unsigned)upload.totalSize);
            } else {
                _otaError = Update.errorString();
                dbg("Web-OTA: Update.end fehlgeschlagen: %s\n", _otaError.c_str());
            }
        }
        _otaInProgress = false;
    } else if (upload.status == UPLOAD_FILE_ABORTED) {
        Update.abort();
        _otaInProgress = false;
        _otaSuccess = false;
        _otaError = "Upload abgebrochen";
        dbg("Web-OTA: Abgebrochen.\n");
    }
}

void WifiWebManager::handleUpdateFinished() {
    if (_otaSuccess && !Update.hasError()) {
        _server.send(200, "text/plain", "OK");
        _rebootPending = true;
        _rebootAtMs = millis() + 800;
    } else {
        const String msg = _otaError.length() > 0 ? _otaError : String("Unbekannter Fehler");
        _server.send(500, "text/plain", msg);
    }
}
