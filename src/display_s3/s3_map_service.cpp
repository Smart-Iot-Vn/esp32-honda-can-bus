#include "s3_map_service.h"

#if defined(ROLE_DISPLAY_S3)

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <JPEGDEC.h>
#undef INTELSHORT
#undef INTELLONG
#undef MOTOSHORT
#undef MOTOLONG
#include <PNGdec.h>
#include <esp_heap_caps.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include "log.h"

static const char *TAG = "S3Map";

namespace {

const S3MapCity kVietnamCities[] = {
    { "Ha Noi",         21.0285, 105.8542 },
    { "TP. Ho Chi Minh",10.7769, 106.7009 },
    { "Da Nang",        16.0544, 108.2022 },
    { "Hai Phong",      20.8449, 106.6881 },
    { "Can Tho",        10.0452, 105.7469 },
    { "Nha Trang",      12.2388, 109.1967 },
    { "Da Lat",         11.9404, 108.4583 },
    { "Hue",            16.4637, 107.5909 },
    { "Ha Long",        20.9505, 107.0734 },
    { "Vung Tau",       10.3460, 107.0843 },
    { "Quy Nhon",       13.7820, 109.2197 },
    { "Buon Ma Thuot",  12.6667, 108.0500 },
    { "Sa Pa",          22.3364, 103.8438 },
    { "Phu Quoc",       10.2289, 103.9572 },
    { "Truong Sa",       8.6447, 111.9192 },
    { "Hoang Sa",       16.5367, 111.6053 }
};

struct PngUserCtx {
    PNG      *png;
    uint16_t *outBuf;
    int       width;
    int       height;
};

int jpegDrawCallback(JPEGDRAW *pDraw) {
    if (pDraw == nullptr || pDraw->pUser == nullptr || pDraw->pPixels == nullptr) {
        return 0;
    }
    uint16_t *dst = static_cast<uint16_t *>(pDraw->pUser);
    const int tileW = static_cast<int>(S3MapService::kTileSize);
    const int copyW = (pDraw->iWidthUsed > 0) ? pDraw->iWidthUsed : pDraw->iWidth;

    for (int row = 0; row < pDraw->iHeight; row++) {
        int dy = pDraw->y + row;
        if (dy < 0 || dy >= tileW) {
            continue;
        }
        const uint16_t *srcRow = pDraw->pPixels + (row * pDraw->iWidth);
        uint16_t *dstRow = dst + (dy * tileW);
        for (int col = 0; col < copyW; col++) {
            int dx = pDraw->x + col;
            if (dx >= 0 && dx < tileW) {
                dstRow[dx] = srcRow[col];
            }
        }
    }
    return 1;
}

int pngDrawCallback(PNGDRAW *pDraw) {
    if (pDraw == nullptr || pDraw->pUser == nullptr) {
        return 0;
    }
    PngUserCtx *ctx = static_cast<PngUserCtx *>(pDraw->pUser);
    if (ctx->png == nullptr || ctx->outBuf == nullptr) {
        return 0;
    }
    const int tileW = static_cast<int>(S3MapService::kTileSize);
    if (pDraw->y < 0 || pDraw->y >= tileW || pDraw->iWidth > tileW) {
        return 1;
    }
    uint16_t *dstRow = ctx->outBuf + (pDraw->y * tileW);
    ctx->png->getLineAsRGB565(pDraw, dstRow, PNG_RGB565_LITTLE_ENDIAN, 0x00000000);
    return 1;
}

} // namespace

S3MapService::S3MapService()
    : _sdSpi(HSPI),
      _initialized(false),
      _sdMounted(false),
      _lastSdRetryMs(0),
      _centerLat(kVietnamCities[0].lat),
      _centerLon(kVietnamCities[0].lon),
      _centerPixelX(0),
      _centerPixelY(0),
      _currentZoom(13),
      _currentProvider(S3MapProvider::GOOGLE_ROAD),
      _followGps(true),
      _currentCityIndex(0),
      _wifiDownloadAllowed(false),
      _isDownloading(false),
      _cacheRevision(0),
      _sdHitCount(0),
      _downloadedCount(0),
      _ramCache{},
      _decodeTempBuf(nullptr),
      _jpegDec(nullptr),
      _pngDec(nullptr),
      _cacheMutex(nullptr),
      _sdMutex(nullptr),
      _downloadQueue(nullptr),
      _downloadTaskHandle(nullptr),
      _stopTask(false) {
    latLonToPixel(_centerLat, _centerLon, _currentZoom, _centerPixelX, _centerPixelY);
}

S3MapService::~S3MapService() {
    end();
}

bool S3MapService::begin() {
    end();

    _cacheMutex = xSemaphoreCreateMutex();
    _sdMutex = xSemaphoreCreateMutex();
    _downloadQueue = xQueueCreate(32, sizeof(DownloadRequest));
    if (_cacheMutex == nullptr || _sdMutex == nullptr || _downloadQueue == nullptr) {
        LOG_E(TAG, "Khong the tao FreeRTOS primitives cho S3MapService!");
        end();
        return false;
    }

    size_t tileBytes = kTileSize * kTileSize * sizeof(uint16_t);
    for (size_t i = 0; i < kMaxRamTiles; i++) {
        _ramCache[i].rgb565Buffer = static_cast<uint16_t *>(
            heap_caps_malloc(tileBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
        );
        if (_ramCache[i].rgb565Buffer == nullptr) {
            LOG_E(TAG, "Khong du PSRAM cho Tile [%u]!", static_cast<unsigned>(i));
            end();
            return false;
        }
        memset(_ramCache[i].rgb565Buffer, 0, tileBytes);
        _ramCache[i].coord = { -1, -1, -1 };
        _ramCache[i].provider = S3MapProvider::GOOGLE_ROAD;
        _ramCache[i].lastAccessMs = 0;
        _ramCache[i].state = S3TileState::EMPTY;
    }

    _decodeTempBuf = static_cast<uint8_t *>(
        heap_caps_malloc(kDecodeTempSize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
    );
    _jpegDec = new (std::nothrow) JPEGDEC();
    _pngDec = new (std::nothrow) PNG();
    if (_decodeTempBuf == nullptr || _jpegDec == nullptr || _pngDec == nullptr) {
        LOG_E(TAG, "Khong du bo nho cap phat decoder JPEG/PNG!");
        end();
        return false;
    }

    initSdCard();

    _stopTask = false;
    BaseType_t taskOk = xTaskCreate(
        downloaderTaskEntry,
        "S3MapDl",
        10240,
        this,
        tskIDLE_PRIORITY + 1,
        &_downloadTaskHandle
    );
    if (taskOk != pdPASS) {
        _downloadTaskHandle = nullptr;
        LOG_W(TAG, "Khong the tao task tai tile nen.");
    }

    _initialized = true;
    LOG_I(TAG, "S3MapService san sang (%u tiles PSRAM = %u KB, SD=%s).",
          static_cast<unsigned>(kMaxRamTiles),
          static_cast<unsigned>((kMaxRamTiles * tileBytes) / 1024U),
          _sdMounted ? "OK" : "NO CARD");
    return true;
}

void S3MapService::end() {
    _stopTask = true;
    if (_downloadTaskHandle != nullptr) {
        for (int i = 0; i < 20 && _isDownloading; i++) {
            vTaskDelay(pdMS_TO_TICKS(50));
        }
        vTaskDelete(_downloadTaskHandle);
        _downloadTaskHandle = nullptr;
    }
    if (_downloadQueue != nullptr) {
        vQueueDelete(_downloadQueue);
        _downloadQueue = nullptr;
    }
    if (_sdMounted) {
        if (_sdMutex != nullptr && xSemaphoreTake(_sdMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
            SD.end();
            _sdSpi.end();
            _sdMounted = false;
            xSemaphoreGive(_sdMutex);
        } else {
            SD.end();
            _sdSpi.end();
            _sdMounted = false;
        }
    }
    if (_jpegDec != nullptr) {
        delete _jpegDec;
        _jpegDec = nullptr;
    }
    if (_pngDec != nullptr) {
        delete _pngDec;
        _pngDec = nullptr;
    }
    if (_decodeTempBuf != nullptr) {
        heap_caps_free(_decodeTempBuf);
        _decodeTempBuf = nullptr;
    }
    for (size_t i = 0; i < kMaxRamTiles; i++) {
        if (_ramCache[i].rgb565Buffer != nullptr) {
            heap_caps_free(_ramCache[i].rgb565Buffer);
            _ramCache[i].rgb565Buffer = nullptr;
        }
        _ramCache[i].state = S3TileState::EMPTY;
    }
    if (_cacheMutex != nullptr) {
        vSemaphoreDelete(_cacheMutex);
        _cacheMutex = nullptr;
    }
    if (_sdMutex != nullptr) {
        vSemaphoreDelete(_sdMutex);
        _sdMutex = nullptr;
    }
    _initialized = false;
}

bool S3MapService::initSdCard() {
    if (PIN_SD_CS < 0 || PIN_SD_SCK < 0 || PIN_SD_MISO < 0 || PIN_SD_MOSI < 0) {
        return false;
    }
    if (_sdMutex != nullptr && xSemaphoreTake(_sdMutex, pdMS_TO_TICKS(200)) != pdTRUE) {
        return false;
    }

    // Dùng HSPI (SPI3_HOST) để không xung đột với bus QSPI LCD trên SPI2_HOST (FSPI)
    pinMode(PIN_SD_CS, OUTPUT);
    digitalWrite(PIN_SD_CS, HIGH);
    _sdSpi.begin(PIN_SD_SCK, PIN_SD_MISO, PIN_SD_MOSI, PIN_SD_CS);
    bool ok = SD.begin(PIN_SD_CS, _sdSpi, 10000000);
    if (ok && SD.cardType() != CARD_NONE) {
        _sdMounted = true;
        LOG_I(TAG, "Da mount MicroSD thanh cong qua HSPI (%llu MB).",
              static_cast<unsigned long long>(SD.cardSize() / (1024ULL * 1024ULL)));
    } else {
        SD.end();
        _sdMounted = false;
        LOG_W(TAG, "Khong phat hien the MicroSD (CS=%d).", PIN_SD_CS);
    }

    if (_sdMutex != nullptr) {
        xSemaphoreGive(_sdMutex);
    }
    _lastSdRetryMs = millis();
    return _sdMounted;
}

void S3MapService::checkSdRecovery(uint32_t now) {
    if (!_sdMounted && (now - _lastSdRetryMs >= kSdRetryIntervalMs)) {
        if (initSdCard()) {
            clearRamCache();
            _cacheRevision = _cacheRevision + 1;
        }
    }
}

void S3MapService::update(uint32_t now, const S3GpsData &gps) {
    if (!_initialized) {
        return;
    }
    checkSdRecovery(now);
    if (_followGps && gps.hasFix) {
        setCenter(gps.latitude, gps.longitude);
    }
}

void S3MapService::latLonToPixel(double lat, double lon, int zoom, int32_t &px, int32_t &py) {
    if (zoom < 0) zoom = 0;
    if (zoom > 19) zoom = 19;

    double worldSize = 256.0 * static_cast<double>(1L << zoom);
    double normX = (lon + 180.0) / 360.0;
    px = static_cast<int32_t>(normX * worldSize);

    if (lat > 85.05112878) lat = 85.05112878;
    if (lat < -85.05112878) lat = -85.05112878;
    double latRad = lat * M_PI / 180.0;
    double normY = (1.0 - log(tan(latRad) + 1.0 / cos(latRad)) / M_PI) / 2.0;
    py = static_cast<int32_t>(normY * worldSize);
}

void S3MapService::pixelToLatLon(int32_t px, int32_t py, int zoom, double &lat, double &lon) {
    if (zoom < 0) zoom = 0;
    if (zoom > 19) zoom = 19;

    double worldSize = 256.0 * static_cast<double>(1L << zoom);
    double normX = static_cast<double>(px) / worldSize;
    lon = normX * 360.0 - 180.0;

    double normY = static_cast<double>(py) / worldSize;
    double n = M_PI - 2.0 * M_PI * normY;
    lat = (180.0 / M_PI) * atan(0.5 * (exp(n) - exp(-n)));
}

void S3MapService::latLonToTile(double lat, double lon, int zoom, int &tileX, int &tileY) {
    int32_t px = 0;
    int32_t py = 0;
    latLonToPixel(lat, lon, zoom, px, py);
    tileX = px / 256;
    tileY = py / 256;
}

double S3MapService::getResolutionMetersPerPixel(double lat, int zoom) {
    if (zoom < 0) zoom = 0;
    if (zoom > 19) zoom = 19;
    return (156543.03392 * cos(lat * M_PI / 180.0)) / static_cast<double>(1L << zoom);
}

void S3MapService::setCenter(double lat, double lon) {
    if (lat > 85.0) lat = 85.0;
    if (lat < -85.0) lat = -85.0;
    if (lon > 180.0) lon = 180.0;
    if (lon < -180.0) lon = -180.0;
    _centerLat = lat;
    _centerLon = lon;
    latLonToPixel(_centerLat, _centerLon, _currentZoom, _centerPixelX, _centerPixelY);
}

void S3MapService::setCenterPixel(int32_t px, int32_t py) {
    int32_t worldSize = 256 * (1L << _currentZoom);
    if (px < 0) px += worldSize;
    if (px >= worldSize) px %= worldSize;
    if (py < 0) py = 0;
    if (py >= worldSize) py = worldSize - 1;
    _centerPixelX = px;
    _centerPixelY = py;
    pixelToLatLon(_centerPixelX, _centerPixelY, _currentZoom, _centerLat, _centerLon);
}

void S3MapService::getCenter(double &lat, double &lon) const {
    lat = _centerLat;
    lon = _centerLon;
}

void S3MapService::getCenterPixel(int32_t &px, int32_t &py) const {
    px = _centerPixelX;
    py = _centerPixelY;
}

void S3MapService::setZoom(int zoom) {
    if (zoom < kMinZoom) zoom = kMinZoom;
    if (zoom > kMaxZoom) zoom = kMaxZoom;
    _currentZoom = zoom;
    latLonToPixel(_centerLat, _centerLon, _currentZoom, _centerPixelX, _centerPixelY);
}

void S3MapService::zoomIn() {
    if (_currentZoom < kMaxZoom) {
        setZoom(_currentZoom + 1);
    }
}

void S3MapService::zoomOut() {
    if (_currentZoom > kMinZoom) {
        setZoom(_currentZoom - 1);
    }
}

void S3MapService::setProvider(S3MapProvider prov) {
    if (_currentProvider != prov) {
        _currentProvider = prov;
        LOG_I(TAG, "Doi lop ban do: %s", getProviderName());
    }
}

void S3MapService::switchProvider() {
    uint8_t next = (static_cast<uint8_t>(_currentProvider) + 1U) % 4U;
    setProvider(static_cast<S3MapProvider>(next));
}

const char *S3MapService::getProviderShortName() const {
    switch (_currentProvider) {
        case S3MapProvider::GOOGLE_ROAD:      return "G-MAP";
        case S3MapProvider::GOOGLE_SATELLITE: return "G-SAT";
        case S3MapProvider::CARTO_DARK:       return "CARTO";
        case S3MapProvider::OSM:              return "OSM";
        default:                              return "MAP";
    }
}

const char *S3MapService::getProviderName() const {
    switch (_currentProvider) {
        case S3MapProvider::GOOGLE_ROAD:      return "Google Duong Pho";
        case S3MapProvider::GOOGLE_SATELLITE: return "Google Ve Tinh";
        case S3MapProvider::CARTO_DARK:       return "Carto Dark";
        case S3MapProvider::OSM:              return "OpenStreetMap";
        default:                              return "Map";
    }
}

size_t S3MapService::getCityCount() {
    return sizeof(kVietnamCities) / sizeof(kVietnamCities[0]);
}

const S3MapCity *S3MapService::getCity(size_t index) {
    if (index >= getCityCount()) {
        return nullptr;
    }
    return &kVietnamCities[index];
}

void S3MapService::moveToCity(size_t index) {
    const S3MapCity *c = getCity(index);
    if (c == nullptr) {
        return;
    }
    _currentCityIndex = index;
    _followGps = false;
    setCenter(c->lat, c->lon);
}

void S3MapService::clearRamCache() {
    if (_cacheMutex != nullptr && xSemaphoreTake(_cacheMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        for (size_t i = 0; i < kMaxRamTiles; i++) {
            _ramCache[i].state = S3TileState::EMPTY;
            _ramCache[i].coord = { -1, -1, -1 };
        }
        xSemaphoreGive(_cacheMutex);
    }
}

const uint16_t *S3MapService::getTileBitmap(int z, int x, int y, S3MapProvider prov, bool *outIsReal) {
    if (outIsReal != nullptr) {
        *outIsReal = false;
    }
    if (!_initialized || _cacheMutex == nullptr || xSemaphoreTake(_cacheMutex, pdMS_TO_TICKS(40)) != pdTRUE) {
        return nullptr;
    }

    int maxTiles = 1 << z;
    if (y < 0 || y >= maxTiles) {
        xSemaphoreGive(_cacheMutex);
        return nullptr;
    }
    x = (x % maxTiles + maxTiles) % maxTiles;

    S3TileCoord reqCoord = { z, x, y };
    uint32_t now = millis();

    for (size_t i = 0; i < kMaxRamTiles; i++) {
        if (_ramCache[i].state != S3TileState::EMPTY &&
            _ramCache[i].coord == reqCoord &&
            _ramCache[i].provider == prov) {
            _ramCache[i].lastAccessMs = now;
            if (_ramCache[i].state == S3TileState::PROCEDURAL && _wifiDownloadAllowed) {
                _ramCache[i].state = S3TileState::DOWNLOADING;
                requestTileDownload(z, x, y, prov);
            } else if (_ramCache[i].state == S3TileState::DOWNLOADING && !_wifiDownloadAllowed) {
                _ramCache[i].state = S3TileState::PROCEDURAL;
            }
            if (outIsReal != nullptr) {
                *outIsReal = (_ramCache[i].state == S3TileState::LOADED);
            }
            const uint16_t *buf = _ramCache[i].rgb565Buffer;
            xSemaphoreGive(_cacheMutex);
            return buf;
        }
    }

    size_t lruIdx = 0;
    uint32_t oldestMs = 0xFFFFFFFFUL;
    for (size_t i = 0; i < kMaxRamTiles; i++) {
        if (_ramCache[i].state == S3TileState::EMPTY) {
            lruIdx = i;
            break;
        }
        if (_ramCache[i].lastAccessMs < oldestMs) {
            oldestMs = _ramCache[i].lastAccessMs;
            lruIdx = i;
        }
    }

    TileSlot &slot = _ramCache[lruIdx];
    slot.coord = reqCoord;
    slot.provider = prov;
    slot.lastAccessMs = now;

    if (_sdMounted && loadTileFromSd(reqCoord, prov, slot.rgb565Buffer)) {
        slot.state = S3TileState::LOADED;
        _sdHitCount++;
        if (outIsReal != nullptr) {
            *outIsReal = true;
        }
    } else {
        generateProceduralTile(reqCoord, prov, slot.rgb565Buffer);
        slot.state = _wifiDownloadAllowed ? S3TileState::DOWNLOADING : S3TileState::PROCEDURAL;
        if (_wifiDownloadAllowed) {
            requestTileDownload(z, x, y, prov);
        }
    }

    const uint16_t *buf = slot.rgb565Buffer;
    xSemaphoreGive(_cacheMutex);
    return buf;
}

void S3MapService::requestTileDownload(int z, int x, int y, S3MapProvider prov) {
    if (!_initialized || _downloadQueue == nullptr || !_wifiDownloadAllowed) {
        return;
    }
    int maxTiles = 1 << z;
    if (y < 0 || y >= maxTiles) {
        return;
    }
    x = (x % maxTiles + maxTiles) % maxTiles;

    DownloadRequest req = { { z, x, y }, prov };
    xQueueSend(_downloadQueue, &req, 0);
}

void S3MapService::formatSdPath(const S3TileCoord &coord, S3MapProvider prov, char *outPath, size_t outLen) const {
    const char *provDir = "gsat";
    const char *ext = "jpg";
    if (prov == S3MapProvider::GOOGLE_ROAD) {
        provDir = "groad";
        ext = "png";
    } else if (prov == S3MapProvider::CARTO_DARK) {
        provDir = "carto";
        ext = "png";
    } else if (prov == S3MapProvider::OSM) {
        provDir = "osm";
        ext = "png";
    }
    snprintf(outPath, outLen, "/map_cache_v2/%s/%d/%d_%d.%s",
             provDir, coord.z, coord.x, coord.y, ext);
}

void S3MapService::formatTileUrl(const S3TileCoord &coord, S3MapProvider prov, char *outUrl, size_t outLen) const {
    int subIdx = abs(coord.x + coord.y) % 4;
    switch (prov) {
        case S3MapProvider::GOOGLE_ROAD:
            snprintf(outUrl, outLen, "https://mt%d.google.com/vt/lyrs=m&hl=vi&x=%d&y=%d&z=%d",
                     subIdx, coord.x, coord.y, coord.z);
            break;
        case S3MapProvider::GOOGLE_SATELLITE:
            snprintf(outUrl, outLen, "https://mt%d.google.com/vt/lyrs=y&hl=vi&x=%d&y=%d&z=%d",
                     subIdx, coord.x, coord.y, coord.z);
            break;
        case S3MapProvider::CARTO_DARK:
            snprintf(outUrl, outLen, "https://%c.basemaps.cartocdn.com/dark_all/%d/%d/%d.png",
                     'a' + subIdx, coord.z, coord.x, coord.y);
            break;
        case S3MapProvider::OSM:
        default:
            snprintf(outUrl, outLen, "https://tile.openstreetmap.org/%d/%d/%d.png",
                     coord.z, coord.x, coord.y);
            break;
    }
}

bool S3MapService::validateImageMagic(const uint8_t *data, size_t len) const {
    if (data == nullptr || len < 8) {
        return false;
    }
    bool isJpg = (data[0] == 0xFF && data[1] == 0xD8 && data[2] == 0xFF);
    bool isPng = (data[0] == 0x89 && data[1] == 0x50 && data[2] == 0x4E && data[3] == 0x47);
    return isJpg || isPng;
}

bool S3MapService::decodeTileBuffer(const uint8_t *raw, size_t rawSize, uint16_t *outBuf) {
    if (raw == nullptr || outBuf == nullptr || rawSize < 16 || _jpegDec == nullptr || _pngDec == nullptr) {
        return false;
    }

    // Kiểm tra Magic Bytes thực tế trước khi đưa vào decoder (Rule 6 AGENTS.md)
    if (raw[0] == 0xFF && raw[1] == 0xD8 && raw[2] == 0xFF) {
        if (_jpegDec->openRAM(const_cast<uint8_t *>(raw), static_cast<int>(rawSize), jpegDrawCallback) == 1) {
            bool dimOk = (_jpegDec->getWidth() == static_cast<int>(kTileSize) &&
                          _jpegDec->getHeight() == static_cast<int>(kTileSize));
            if (dimOk) {
                _jpegDec->setPixelType(RGB565_LITTLE_ENDIAN);
                _jpegDec->setUserPointer(outBuf);
                int rc = _jpegDec->decode(0, 0, 0);
                _jpegDec->close();
                return (rc == 1);
            }
            _jpegDec->close();
        }
        return false;
    }

    if (raw[0] == 0x89 && raw[1] == 0x50 && raw[2] == 0x4E && raw[3] == 0x47) {
        if (_pngDec->openRAM(const_cast<uint8_t *>(raw), static_cast<int>(rawSize), pngDrawCallback) == PNG_SUCCESS) {
            bool dimOk = (_pngDec->getWidth() == static_cast<int>(kTileSize) &&
                          _pngDec->getHeight() == static_cast<int>(kTileSize));
            if (dimOk) {
                PngUserCtx ctx = { _pngDec, outBuf, _pngDec->getWidth(), _pngDec->getHeight() };
                int rc = _pngDec->decode(&ctx, 0);
                _pngDec->close();
                return (rc == PNG_SUCCESS);
            }
            _pngDec->close();
        }
        return false;
    }

    return false;
}

bool S3MapService::loadTileFromSd(const S3TileCoord &coord, S3MapProvider prov, uint16_t *outBuf) {
    if (!_sdMounted || outBuf == nullptr || _decodeTempBuf == nullptr || _sdMutex == nullptr) {
        return false;
    }

    char path[96];
    formatSdPath(coord, prov, path, sizeof(path));

    if (xSemaphoreTake(_sdMutex, pdMS_TO_TICKS(100)) != pdTRUE) {
        return false;
    }

    if (!SD.exists(path)) {
        xSemaphoreGive(_sdMutex);
        return false;
    }

    File f = SD.open(path, FILE_READ);
    if (!f) {
        xSemaphoreGive(_sdMutex);
        return false;
    }

    size_t sz = f.size();
    if (sz < 256 || sz > kDecodeTempSize) {
        f.close();
        if (sz < 256) {
            SD.remove(path);
        }
        xSemaphoreGive(_sdMutex);
        return false;
    }

    size_t bytesRead = f.read(_decodeTempBuf, sz);
    f.close();
    xSemaphoreGive(_sdMutex);

    if (bytesRead != sz || !validateImageMagic(_decodeTempBuf, bytesRead)) {
        if (xSemaphoreTake(_sdMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            SD.remove(path);
            xSemaphoreGive(_sdMutex);
        }
        return false;
    }

    bool ok = decodeTileBuffer(_decodeTempBuf, bytesRead, outBuf);
    if (!ok) {
        LOG_W(TAG, "Giai ma tile loi, xoa file hong: %s", path);
        if (xSemaphoreTake(_sdMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            SD.remove(path);
            xSemaphoreGive(_sdMutex);
        }
    }
    return ok;
}

void S3MapService::generateProceduralTile(const S3TileCoord &coord, S3MapProvider prov, uint16_t *outBuf) {
    if (outBuf == nullptr) {
        return;
    }

    uint16_t bgCol = 0x0884;
    uint16_t gridCol = 0x18C4;
    uint16_t borderCol = 0x1A6B;
    if (prov == S3MapProvider::GOOGLE_ROAD) {
        bgCol = 0x10A3;
        gridCol = 0x2146;
    } else if (prov == S3MapProvider::CARTO_DARK) {
        bgCol = 0x0841;
        gridCol = 0x18E3;
    } else if (prov == S3MapProvider::OSM) {
        bgCol = 0x10E4;
        gridCol = 0x2187;
    }

    for (size_t i = 0; i < kTileSize * kTileSize; i++) {
        outBuf[i] = bgCol;
    }

    for (size_t y = 0; y < kTileSize; y++) {
        uint16_t *row = outBuf + y * kTileSize;
        if (y == 0) {
            for (size_t x = 0; x < kTileSize; x++) row[x] = borderCol;
        } else if ((y & 63U) == 0) {
            for (size_t x = 0; x < kTileSize; x++) row[x] = gridCol;
        } else {
            row[0] = borderCol;
            row[64] = gridCol;
            row[128] = gridCol;
            row[192] = gridCol;
        }
    }
    (void)coord;
}

bool S3MapService::ensureSdDirectories(const char *dirPath) {
    if (dirPath == nullptr || dirPath[0] == '\0') {
        return false;
    }
    if (SD.exists(dirPath)) {
        return true;
    }
    char tmp[96];
    strncpy(tmp, dirPath, sizeof(tmp) - 1);
    tmp[sizeof(tmp) - 1] = '\0';

    size_t len = strlen(tmp);
    for (size_t i = 1; i < len; i++) {
        if (tmp[i] == '/') {
            tmp[i] = '\0';
            if (!SD.exists(tmp)) {
                SD.mkdir(tmp);
            }
            tmp[i] = '/';
        }
    }
    if (!SD.exists(tmp)) {
        return SD.mkdir(tmp);
    }
    return true;
}

void S3MapService::downloaderTaskEntry(void *param) {
    S3MapService *self = static_cast<S3MapService *>(param);
    if (self != nullptr) {
        self->runDownloaderTask();
    }
    vTaskDelete(nullptr);
}

void S3MapService::runDownloaderTask() {
    DownloadRequest req = {};
    while (!_stopTask) {
        if (xQueueReceive(_downloadQueue, &req, pdMS_TO_TICKS(200)) != pdTRUE) {
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }
        if (_stopTask || !_wifiDownloadAllowed || !_sdMounted || WiFi.status() != WL_CONNECTED) {
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }

        char sdPath[96];
        formatSdPath(req.coord, req.provider, sdPath, sizeof(sdPath));

        bool alreadyExists = false;
        if (_sdMutex != nullptr && xSemaphoreTake(_sdMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            alreadyExists = SD.exists(sdPath);
            xSemaphoreGive(_sdMutex);
        }
        if (alreadyExists) {
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }

        _isDownloading = true;
        char url[180];
        formatTileUrl(req.coord, req.provider, url, sizeof(url));

        WiFiClientSecure client;
        client.setInsecure();
        client.setTimeout(4000);

        HTTPClient http;
        http.setTimeout(4000);
        http.setUserAgent("Mozilla/5.0 (ESP32-S3 Map)");

        if (http.begin(client, url)) {
            int httpCode = http.GET();
            if (httpCode == HTTP_CODE_OK) {
                char tmpPath[104];
                snprintf(tmpPath, sizeof(tmpPath), "%s.tmp", sdPath);

                if (_sdMutex != nullptr && xSemaphoreTake(_sdMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
                    char dirBuf[96];
                    strncpy(dirBuf, tmpPath, sizeof(dirBuf) - 1);
                    dirBuf[sizeof(dirBuf) - 1] = '\0';
                    char *lastSlash = strrchr(dirBuf, '/');
                    if (lastSlash != nullptr && lastSlash > dirBuf) {
                        *lastSlash = '\0';
                        ensureSdDirectories(dirBuf);
                    }

                    File f = SD.open(tmpPath, FILE_WRITE);
                    int written = -1;
                    if (f) {
                        written = http.writeToStream(&f);
                        f.flush();
                        f.close();
                    }

                    bool savedOk = false;
                    if (written >= 512) {
                        uint8_t hdr[8] = {0};
                        File chk = SD.open(tmpPath, FILE_READ);
                        if (chk) {
                            size_t r = chk.read(hdr, sizeof(hdr));
                            chk.close();
                            if (validateImageMagic(hdr, r)) {
                                SD.remove(sdPath);
                                savedOk = SD.rename(tmpPath, sdPath);
                            }
                        }
                    }
                    if (!savedOk) {
                        SD.remove(tmpPath);
                    }
                    xSemaphoreGive(_sdMutex);

                    if (savedOk) {
                        _downloadedCount++;
                        if (_cacheMutex != nullptr && xSemaphoreTake(_cacheMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
                            for (size_t i = 0; i < kMaxRamTiles; i++) {
                                if (_ramCache[i].coord == req.coord && _ramCache[i].provider == req.provider) {
                                    if (loadTileFromSd(req.coord, req.provider, _ramCache[i].rgb565Buffer)) {
                                        _ramCache[i].state = S3TileState::LOADED;
                                        _cacheRevision = _cacheRevision + 1;
                                    }
                                    break;
                                }
                            }
                            xSemaphoreGive(_cacheMutex);
                        }
                        LOG_I(TAG, "Da tai & luu SD tile [%d/%d/%d] (%d bytes).",
                              req.coord.z, req.coord.x, req.coord.y, written);
                    }
                }
            } else {
                LOG_W(TAG, "HTTP %d cho tile [%d/%d/%d]", httpCode, req.coord.z, req.coord.x, req.coord.y);
            }
            http.end();
        }
        client.stop();
        _isDownloading = false;
        vTaskDelay(pdMS_TO_TICKS(60));
    }
}

#endif // ROLE_DISPLAY_S3
