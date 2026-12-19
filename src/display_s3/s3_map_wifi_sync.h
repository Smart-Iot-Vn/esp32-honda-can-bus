#pragma once

#if defined(ROLE_DISPLAY_S3)

#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>

enum class S3WifiSyncState : uint8_t {
    OFF = 0,
    CONNECTING,
    CONNECTED,
    AP_PORTAL
};

/**
 * @brief Quản lý chế độ đồng bộ Wi-Fi / Captive Portal để tải cache bản đồ xuống SD rồi khôi phục ESP-NOW.
 */
class S3MapWifiSync {
public:
    S3MapWifiSync();
    ~S3MapWifiSync();

    S3MapWifiSync(const S3MapWifiSync &) = delete;
    S3MapWifiSync &operator=(const S3MapWifiSync &) = delete;

    void begin();
    void end();
    void update(uint32_t now);

    bool startSync();
    void stopSync();
    void startApPortal();

    bool saveCredentials(const char *ssid, const char *password);
    bool hasCredentials() const { return _ssid[0] != '\0'; }
    const char *getSsid() const { return _ssid; }
    S3WifiSyncState getState() const { return _state; }
    bool isActive() const { return _state != S3WifiSyncState::OFF; }
    bool isConnected() const { return _state == S3WifiSyncState::CONNECTED && WiFi.status() == WL_CONNECTED; }
    const char *getStateText() const;

private:
    static constexpr uint32_t kReconnectIntervalMs = 12000;
    static constexpr uint32_t kConnectTimeoutMs    = 20000;
    static constexpr uint16_t kDnsPort             = 53;

    void loadCredentialsFromNvs();
    void startStaConnect(uint32_t now);
    void stopServers();

    void handleRoot();
    void handleStatus();
    void handleScan();
    void handleSave();
    void handleRestart();
    static bool extractJsonField(const String &json, const char *key, char *outVal, size_t outLen);

    Preferences     _prefs;
    WebServer      *_webServer;
    DNSServer      *_dnsServer;
    bool            _littleFsMounted;

    S3WifiSyncState _state;
    char            _ssid[33];
    char            _password[65];
    uint32_t        _connectStartMs;
    uint32_t        _lastReconnectMs;
};

#endif // ROLE_DISPLAY_S3
