#pragma once

#if defined(ROLE_DISPLAY_S3)

#include <Arduino.h>
#include <SPI.h>
#include <SD.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include "pin_config.h"
#include "s3_gps_service.h"

class JPEGDEC;
class PNG;

enum class S3MapProvider : uint8_t {
    GOOGLE_ROAD      = 0,
    GOOGLE_SATELLITE = 1,
    CARTO_DARK       = 2,
    OSM              = 3
};

struct S3MapCity {
    const char *name;
    double      lat;
    double      lon;
};

struct S3TileCoord {
    int z;
    int x;
    int y;

    bool operator==(const S3TileCoord &other) const {
        return z == other.z && x == other.x && y == other.y;
    }
};

enum class S3TileState : uint8_t {
    EMPTY = 0,
    PROCEDURAL,
    DOWNLOADING,
    LOADED
};

/**
 * @brief Dịch vụ Bản đồ Slippy Map (Web Mercator, SD Cache /map_cache_v2, PSRAM LRU Cache & WiFi Downloader).
 */
class S3MapService {
public:
    static constexpr size_t kTileSize      = 256;
    static constexpr size_t kMaxRamTiles   = 12;   // 12 x 128KB = 1.5MB PSRAM
    static constexpr int    kMinZoom       = 4;
    static constexpr int    kMaxZoom       = 18;

    S3MapService();
    ~S3MapService();

    S3MapService(const S3MapService &) = delete;
    S3MapService &operator=(const S3MapService &) = delete;

    bool begin();
    void end();
    void update(uint32_t now, const S3GpsData &gps);

    // Chuyển đổi tọa độ Web Mercator (EPSG:3857)
    static void latLonToPixel(double lat, double lon, int zoom, int32_t &px, int32_t &py);
    static void pixelToLatLon(int32_t px, int32_t py, int zoom, double &lat, double &lon);
    static void latLonToTile(double lat, double lon, int zoom, int &tileX, int &tileY);
    static double getResolutionMetersPerPixel(double lat, int zoom);

    // Điều khiển Viewport
    void setCenter(double lat, double lon);
    void setCenterPixel(int32_t px, int32_t py);
    void getCenter(double &lat, double &lon) const;
    void getCenterPixel(int32_t &px, int32_t &py) const;

    void setZoom(int zoom);
    int getZoom() const { return _currentZoom; }
    void zoomIn();
    void zoomOut();

    void setProvider(S3MapProvider prov);
    void switchProvider();
    S3MapProvider getProvider() const { return _currentProvider; }
    const char *getProviderShortName() const;
    const char *getProviderName() const;

    void setFollowGps(bool follow) { _followGps = follow; }
    bool isFollowGps() const { return _followGps; }

    void setWifiDownloadAllowed(bool allowed) { _wifiDownloadAllowed = allowed; }
    bool isWifiDownloadAllowed() const { return _wifiDownloadAllowed; }
    bool isDownloading() const { return _isDownloading; }
    bool isSdMounted() const { return _sdMounted; }
    uint32_t getCacheRevision() const { return _cacheRevision; }
    uint32_t getSdHitCount() const { return _sdHitCount; }
    uint32_t getDownloadedCount() const { return _downloadedCount; }

    // Tỉnh/Thành Việt Nam
    static size_t getCityCount();
    static const S3MapCity *getCity(size_t index);
    void moveToCity(size_t index);
    size_t getCurrentCityIndex() const { return _currentCityIndex; }

    // Truy xuất tile RGB565 256x256 cho renderer
    const uint16_t *getTileBitmap(int z, int x, int y, S3MapProvider prov, bool *outIsReal = nullptr);
    void requestTileDownload(int z, int x, int y, S3MapProvider prov);
    void clearRamCache();

private:
    static constexpr uint32_t kSdRetryIntervalMs = 8000;
    static constexpr size_t   kDecodeTempSize    = 128 * 1024;

    struct TileSlot {
        S3TileCoord   coord;
        S3MapProvider provider;
        uint16_t     *rgb565Buffer;
        uint32_t      lastAccessMs;
        S3TileState   state;
    };

    struct DownloadRequest {
        S3TileCoord   coord;
        S3MapProvider provider;
    };

    bool initSdCard();
    void checkSdRecovery(uint32_t now);
    bool loadTileFromSd(const S3TileCoord &coord, S3MapProvider prov, uint16_t *outBuf);
    bool decodeTileBuffer(const uint8_t *raw, size_t rawSize, uint16_t *outBuf);
    void generateProceduralTile(const S3TileCoord &coord, S3MapProvider prov, uint16_t *outBuf);
    void formatSdPath(const S3TileCoord &coord, S3MapProvider prov, char *outPath, size_t outLen) const;
    void formatTileUrl(const S3TileCoord &coord, S3MapProvider prov, char *outUrl, size_t outLen) const;
    bool ensureSdDirectories(const char *dirPath);
    bool validateImageMagic(const uint8_t *data, size_t len) const;

    static void downloaderTaskEntry(void *param);
    void runDownloaderTask();

    SPIClass         _sdSpi;
    bool             _initialized;
    bool             _sdMounted;
    uint32_t         _lastSdRetryMs;

    double           _centerLat;
    double           _centerLon;
    int32_t          _centerPixelX;
    int32_t          _centerPixelY;
    int              _currentZoom;
    S3MapProvider    _currentProvider;
    bool             _followGps;
    size_t           _currentCityIndex;

    volatile bool    _wifiDownloadAllowed;
    volatile bool    _isDownloading;
    volatile uint32_t _cacheRevision;
    uint32_t         _sdHitCount;
    uint32_t         _downloadedCount;

    TileSlot         _ramCache[kMaxRamTiles];
    uint8_t         *_decodeTempBuf;
    JPEGDEC         *_jpegDec;
    PNG             *_pngDec;

    SemaphoreHandle_t _cacheMutex;
    SemaphoreHandle_t _sdMutex;
    QueueHandle_t     _downloadQueue;
    TaskHandle_t      _downloadTaskHandle;
    volatile bool     _stopTask;
};

#endif // ROLE_DISPLAY_S3
