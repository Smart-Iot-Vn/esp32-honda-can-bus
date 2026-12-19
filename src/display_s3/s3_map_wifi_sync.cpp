#include "s3_map_wifi_sync.h"

#if defined(ROLE_DISPLAY_S3)

#include <LittleFS.h>
#include <cstdio>
#include <cstring>
#include "log.h"

static const char *TAG = "S3WifiSync";
static const char *kNvsNs = "s3_wifi";
static const char *kKeySsid = "ssid";
static const char *kKeyPass = "pass";
static const char *kApSsid = "ESP32-S3-MAP-SYNC";

S3MapWifiSync::S3MapWifiSync()
    : _webServer(nullptr),
      _dnsServer(nullptr),
      _littleFsMounted(false),
      _state(S3WifiSyncState::OFF),
      _ssid{0},
      _password{0},
      _connectStartMs(0),
      _lastReconnectMs(0) {
}

S3MapWifiSync::~S3MapWifiSync() {
    end();
}

void S3MapWifiSync::begin() {
    loadCredentialsFromNvs();
}

void S3MapWifiSync::end() {
    stopSync();
}

void S3MapWifiSync::loadCredentialsFromNvs() {
    if (!_prefs.begin(kNvsNs, true)) {
        _ssid[0] = '\0';
        _password[0] = '\0';
        return;
    }
    String s = _prefs.getString(kKeySsid, "");
    String p = _prefs.getString(kKeyPass, "");
    _prefs.end();

    strncpy(_ssid, s.c_str(), sizeof(_ssid) - 1);
    _ssid[sizeof(_ssid) - 1] = '\0';
    strncpy(_password, p.c_str(), sizeof(_password) - 1);
    _password[sizeof(_password) - 1] = '\0';
}

bool S3MapWifiSync::saveCredentials(const char *ssid, const char *password) {
    if (ssid == nullptr || ssid[0] == '\0') {
        return false;
    }
    const char *safePass = (password != nullptr) ? password : "";
    if (strncmp(_ssid, ssid, sizeof(_ssid) - 1) == 0 &&
        strncmp(_password, safePass, sizeof(_password) - 1) == 0) {
        return true;
    }

    if (!_prefs.begin(kNvsNs, false)) {
        return false;
    }
    _prefs.putString(kKeySsid, ssid);
    _prefs.putString(kKeyPass, safePass);
    _prefs.end();

    strncpy(_ssid, ssid, sizeof(_ssid) - 1);
    _ssid[sizeof(_ssid) - 1] = '\0';
    strncpy(_password, safePass, sizeof(_password) - 1);
    _password[sizeof(_password) - 1] = '\0';
    LOG_I(TAG, "Da luu WiFi NVS: SSID=%s", _ssid);
    return true;
}

const char *S3MapWifiSync::getStateText() const {
    switch (_state) {
        case S3WifiSyncState::OFF:        return "OFF";
        case S3WifiSyncState::CONNECTING: return "CONN...";
        case S3WifiSyncState::CONNECTED:  return "WIFI OK";
        case S3WifiSyncState::AP_PORTAL:  return "AP 192.168.4.1";
        default:                          return "OFF";
    }
}

void S3MapWifiSync::stopServers() {
    if (_webServer != nullptr) {
        _webServer->stop();
        delete _webServer;
        _webServer = nullptr;
    }
    if (_dnsServer != nullptr) {
        _dnsServer->stop();
        delete _dnsServer;
        _dnsServer = nullptr;
    }
    if (_littleFsMounted) {
        LittleFS.end();
        _littleFsMounted = false;
    }
}

bool S3MapWifiSync::startSync() {
    loadCredentialsFromNvs();
    if (_ssid[0] == '\0') {
        startApPortal();
        return true;
    }
    startStaConnect(millis());
    return true;
}

void S3MapWifiSync::stopSync() {
    stopServers();
    if (_state != S3WifiSyncState::OFF) {
        WiFi.disconnect(true, true);
        WiFi.mode(WIFI_OFF);
        _state = S3WifiSyncState::OFF;
        LOG_I(TAG, "Da tat WiFi Sync.");
    }
}

void S3MapWifiSync::startStaConnect(uint32_t now) {
    stopServers();
    WiFi.disconnect(false, true);
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    WiFi.begin(_ssid, _password);

    _state = S3WifiSyncState::CONNECTING;
    _connectStartMs = now;
    _lastReconnectMs = now;
    LOG_I(TAG, "Dang ket noi WiFi '%s' de dong bo map...", _ssid);
}

void S3MapWifiSync::startApPortal() {
    stopServers();
    WiFi.disconnect(false, true);
    WiFi.mode(WIFI_AP_STA);
    WiFi.softAP(kApSsid);

    _littleFsMounted = LittleFS.begin(false);
    if (!_littleFsMounted) {
        LOG_W(TAG, "Khong mount duoc LittleFS, dung trang cau hinh du phong.");
    }

    _dnsServer = new (std::nothrow) DNSServer();
    if (_dnsServer != nullptr) {
        _dnsServer->start(kDnsPort, "*", WiFi.softAPIP());
    }

    _webServer = new (std::nothrow) WebServer(80);
    if (_webServer != nullptr) {
        _webServer->on("/", HTTP_GET, [this]() { handleRoot(); });
        _webServer->on("/status", HTTP_GET, [this]() { handleStatus(); });
        _webServer->on("/scan", HTTP_GET, [this]() { handleScan(); });
        _webServer->on("/save", HTTP_POST, [this]() { handleSave(); });
        _webServer->on("/restart", HTTP_POST, [this]() { handleRestart(); });
        _webServer->onNotFound([this]() { handleRoot(); });
        _webServer->begin();
    }

    _state = S3WifiSyncState::AP_PORTAL;
    LOG_I(TAG, "Captive Portal san sang: AP='%s' IP=%s",
          kApSsid, WiFi.softAPIP().toString().c_str());
}

void S3MapWifiSync::update(uint32_t now) {
    if (_state == S3WifiSyncState::OFF) {
        return;
    }

    if (_state == S3WifiSyncState::AP_PORTAL) {
        if (_dnsServer != nullptr) {
            _dnsServer->processNextRequest();
        }
        if (_webServer != nullptr) {
            _webServer->handleClient();
        }
        return;
    }

    if (WiFi.status() == WL_CONNECTED) {
        if (_state != S3WifiSyncState::CONNECTED) {
            _state = S3WifiSyncState::CONNECTED;
            LOG_I(TAG, "WiFi Sync da ket noi! IP=%s Ch=%d",
                  WiFi.localIP().toString().c_str(), WiFi.channel());
        }
        return;
    }

    if (_state == S3WifiSyncState::CONNECTED) {
        LOG_W(TAG, "Mat ket noi WiFi, se thu ket noi lai...");
        _state = S3WifiSyncState::CONNECTING;
        _connectStartMs = now;
        _lastReconnectMs = now;
    }

    if (now - _connectStartMs >= kConnectTimeoutMs) {
        LOG_W(TAG, "Ket noi WiFi qua thoi gian -> chuyen Captive Portal.");
        startApPortal();
        return;
    }

    if (now - _lastReconnectMs >= kReconnectIntervalMs) {
        _lastReconnectMs = now;
        WiFi.disconnect(false, false);
        WiFi.begin(_ssid, _password);
    }
}

void S3MapWifiSync::handleRoot() {
    if (_webServer == nullptr) {
        return;
    }
    if (_littleFsMounted && LittleFS.exists("/index.html")) {
        File f = LittleFS.open("/index.html", "r");
        if (f) {
            _webServer->streamFile(f, "text/html");
            f.close();
            return;
        }
    }
    static const char kFallbackHtml[] =
        "<!doctype html><html><head><meta charset='utf-8'>"
        "<meta name='viewport' content='width=device-width,initial-scale=1'>"
        "<title>S3 Map WiFi Setup</title></head>"
        "<body style='font-family:sans-serif;background:#0a0d14;color:#fff;padding:24px'>"
        "<h2>ESP32-S3 Map WiFi Setup</h2>"
        "<form onsubmit=\"event.preventDefault();fetch('/save',{method:'POST',"
        "headers:{'Content-Type':'application/json'},"
        "body:JSON.stringify({ssid:s.value,password:p.value})}).then(()=>alert('Saved!'))\">"
        "<p>SSID:<br><input id='s' style='width:100%;padding:8px'></p>"
        "<p>Password:<br><input id='p' type='password' style='width:100%;padding:8px'></p>"
        "<button style='padding:10px 20px'>Luu & Ket Noi</button></form>"
        "</body></html>";
    _webServer->send(200, "text/html", kFallbackHtml);
}

void S3MapWifiSync::handleStatus() {
    if (_webServer == nullptr) {
        return;
    }
    char json[160];
    snprintf(json, sizeof(json), "{\"connected\":%s,\"ssid\":\"%s\",\"ip\":\"%s\"}",
             (WiFi.status() == WL_CONNECTED) ? "true" : "false",
             _ssid,
             WiFi.softAPIP().toString().c_str());
    _webServer->send(200, "application/json", json);
}

void S3MapWifiSync::handleScan() {
    if (_webServer == nullptr) {
        return;
    }
    int n = WiFi.scanNetworks(false, false);
    String out = "[";
    int added = 0;
    for (int i = 0; i < n && added < 15; i++) {
        String ss = WiFi.SSID(i);
        if (ss.isEmpty()) {
            continue;
        }
        if (added > 0) {
            out += ",";
        }
        out += "{\"ssid\":\"";
        out += ss;
        out += "\",\"rssi\":";
        out += String(WiFi.RSSI(i));
        out += ",\"secure\":";
        out += (WiFi.encryptionType(i) != WIFI_AUTH_OPEN) ? "true" : "false";
        out += "}";
        added++;
    }
    out += "]";
    WiFi.scanDelete();
    _webServer->send(200, "application/json", out);
}

bool S3MapWifiSync::extractJsonField(const String &json, const char *key, char *outVal, size_t outLen) {
    if (key == nullptr || outVal == nullptr || outLen == 0) {
        return false;
    }
    outVal[0] = '\0';
    String pat = String("\"") + key + "\"";
    int kIdx = json.indexOf(pat);
    if (kIdx < 0) {
        return false;
    }
    int colon = json.indexOf(':', kIdx + pat.length());
    if (colon < 0) {
        return false;
    }
    int q1 = json.indexOf('"', colon + 1);
    if (q1 < 0) {
        return false;
    }
    int q2 = q1 + 1;
    size_t w = 0;
    while (q2 < static_cast<int>(json.length()) && w < outLen - 1) {
        char c = json[q2++];
        if (c == '\\' && q2 < static_cast<int>(json.length())) {
            outVal[w++] = json[q2++];
        } else if (c == '"') {
            break;
        } else {
            outVal[w++] = c;
        }
    }
    outVal[w] = '\0';
    return true;
}

void S3MapWifiSync::handleSave() {
    if (_webServer == nullptr) {
        return;
    }
    String body = _webServer->arg("plain");
    char ssidBuf[33] = {0};
    char passBuf[65] = {0};
    if (extractJsonField(body, "ssid", ssidBuf, sizeof(ssidBuf)) && ssidBuf[0] != '\0') {
        extractJsonField(body, "password", passBuf, sizeof(passBuf));
        saveCredentials(ssidBuf, passBuf);
        _webServer->send(200, "application/json", "{\"ok\":true}");
        startStaConnect(millis());
    } else {
        _webServer->send(400, "application/json", "{\"ok\":false}");
    }
}

void S3MapWifiSync::handleRestart() {
    if (_webServer != nullptr) {
        _webServer->send(200, "application/json", "{\"ok\":true}");
    }
    stopSync();
}

#endif // ROLE_DISPLAY_S3
