#include "espnow_security_helper.h"

#include <Preferences.h>
#include <cstdio>
#include <cstring>
#include "log.h"

#if defined(__has_include)
  #if __has_include("env_secrets.h")
    #include "env_secrets.h"
  #endif
#endif

#ifndef ENV_ESPNOW_SECURITY_STRICT
  #define ENV_ESPNOW_SECURITY_STRICT 1
#endif
#ifndef ENV_ESPNOW_ALLOW_CLEAR_DTC
  #define ENV_ESPNOW_ALLOW_CLEAR_DTC 1
#endif
#ifndef ENV_ESPNOW_PMK_BYTES
  #define ENV_ESPNOW_PMK_BYTES { 0 }
#endif
#ifndef ENV_ESPNOW_LMK_BYTES
  #define ENV_ESPNOW_LMK_BYTES { 0 }
#endif
#ifndef ENV_ESPNOW_HMAC_KEY_BYTES
  #define ENV_ESPNOW_HMAC_KEY_BYTES { 0 }
#endif
#ifndef ENV_ESPNOW_LMK_READER_BYTES
  #define ENV_ESPNOW_LMK_READER_BYTES ENV_ESPNOW_LMK_BYTES
#endif
#ifndef ENV_ESPNOW_LMK_SIM_BYTES
  #define ENV_ESPNOW_LMK_SIM_BYTES ENV_ESPNOW_LMK_BYTES
#endif
#ifndef ENV_ESPNOW_LMK_OLED_BYTES
  #define ENV_ESPNOW_LMK_OLED_BYTES ENV_ESPNOW_LMK_BYTES
#endif
#ifndef ENV_ESPNOW_LMK_S3_BYTES
  #define ENV_ESPNOW_LMK_S3_BYTES ENV_ESPNOW_LMK_BYTES
#endif
#ifndef ENV_MAC_CAN_READER_VALID
  #define ENV_MAC_CAN_READER_VALID 0
  #define ENV_MAC_CAN_READER_BYTES { 0, 0, 0, 0, 0, 0 }
#endif
#ifndef ENV_MAC_CAN_SIM_VALID
  #define ENV_MAC_CAN_SIM_VALID 0
  #define ENV_MAC_CAN_SIM_BYTES { 0, 0, 0, 0, 0, 0 }
#endif
#ifndef ENV_MAC_DASHBOARD_OLED_VALID
  #define ENV_MAC_DASHBOARD_OLED_VALID 0
  #define ENV_MAC_DASHBOARD_OLED_BYTES { 0, 0, 0, 0, 0, 0 }
#endif
#ifndef ENV_MAC_DASHBOARD_S3_VALID
  #define ENV_MAC_DASHBOARD_S3_VALID 0
  #define ENV_MAC_DASHBOARD_S3_BYTES { 0, 0, 0, 0, 0, 0 }
#endif

static const char *TAG = "EspNowSec";
static const char *kNvsSecNamespace = "sec_cfg";
static const char *kNvsKeyEpoch = "epoch";
static const char *kNvsPeerNamespace = "sec_peers";
static const char *kNvsKeyPeerCount = "cnt";

static bool isNonZeroUnicastMac(const uint8_t mac[CAN_MAC_LEN]) {
    if (mac == nullptr) {
        return false;
    }
    bool allZero = true;
    bool allFf = true;
    for (size_t i = 0; i < CAN_MAC_LEN; ++i) {
        if (mac[i] != 0x00) allZero = false;
        if (mac[i] != 0xFF) allFf = false;
    }
    return (!allZero && !allFf && ((mac[0] & 0x01) == 0));
}

static int hexNibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

void EspNowSecurityHelper::formatMac(const uint8_t mac[CAN_MAC_LEN], char *outBuf, size_t outSize) {
    if (outBuf == nullptr || outSize < 18) {
        return;
    }
    snprintf(outBuf, outSize, "%02X:%02X:%02X:%02X:%02X:%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}

bool EspNowSecurityHelper::parseMacString(const char *str, uint8_t outMac[CAN_MAC_LEN]) {
    if (str == nullptr || outMac == nullptr) {
        return false;
    }
    uint8_t nibbles[12] = {};
    size_t count = 0;
    for (size_t i = 0; str[i] != '\0'; ++i) {
        char c = str[i];
        if (c == ':' || c == '-' || c == ' ') {
            continue;
        }
        int val = hexNibble(c);
        if (val < 0 || count >= 12) {
            return false;
        }
        nibbles[count++] = static_cast<uint8_t>(val);
    }
    if (count != 12) {
        return false;
    }
    for (size_t i = 0; i < CAN_MAC_LEN; ++i) {
        outMac[i] = static_cast<uint8_t>((nibbles[i * 2] << 4) | nibbles[i * 2 + 1]);
    }
    return isNonZeroUnicastMac(outMac);
}

bool EspNowSecurityHelper::parseHex16String(const char *str, uint8_t outKey[CAN_KEY_LEN]) {
    if (str == nullptr || outKey == nullptr) {
        return false;
    }
    uint8_t nibbles[32] = {};
    size_t count = 0;
    for (size_t i = 0; str[i] != '\0'; ++i) {
        char c = str[i];
        if (c == ' ' || c == ':' || c == '-') {
            continue;
        }
        int val = hexNibble(c);
        if (val < 0 || count >= 32) {
            return false;
        }
        nibbles[count++] = static_cast<uint8_t>(val);
    }
    if (count != 32) {
        return false;
    }
    for (size_t i = 0; i < CAN_KEY_LEN; ++i) {
        outKey[i] = static_cast<uint8_t>((nibbles[i * 2] << 4) | nibbles[i * 2 + 1]);
    }
    return true;
}

uint32_t EspNowSecurityHelper::nextBootEpochFromNvs() {
    uint32_t epoch = 1;
    Preferences prefs;
    if (prefs.begin(kNvsSecNamespace, false)) {
        epoch = prefs.getUInt(kNvsKeyEpoch, 0) + 1U;
        if (epoch == 0) {
            epoch = 1;
        }
        prefs.putUInt(kNvsKeyEpoch, epoch);
        prefs.end();
    }
    return epoch;
}

size_t EspNowSecurityHelper::loadNvsPeers(EspNowPeerConfig *outPeers, size_t maxPeers) {
    if (outPeers == nullptr || maxPeers == 0) {
        return 0;
    }

    Preferences prefs;
    if (!prefs.begin(kNvsPeerNamespace, true)) {
        return 0;
    }

    uint8_t rawCount = prefs.getUChar(kNvsKeyPeerCount, 0);
    size_t loaded = 0;
    for (uint8_t i = 0; i < rawCount && loaded < maxPeers && i < EspNowCanService::kMaxTrustedPeers; ++i) {
        char mKey[8] = {0};
        char kKey[8] = {0};
        snprintf(mKey, sizeof(mKey), "m%u", static_cast<unsigned>(i));
        snprintf(kKey, sizeof(kKey), "k%u", static_cast<unsigned>(i));

        EspNowPeerConfig cfg = {};
        size_t mRead = prefs.getBytes(mKey, cfg.mac, CAN_MAC_LEN);
        size_t kRead = prefs.getBytes(kKey, cfg.lmk, CAN_KEY_LEN);
        cfg.encrypt = true;

        if (mRead == CAN_MAC_LEN && kRead == CAN_KEY_LEN && isNonZeroUnicastMac(cfg.mac)) {
            outPeers[loaded++] = cfg;
        }
    }
    prefs.end();
    return loaded;
}

bool EspNowSecurityHelper::saveNvsPeers(const EspNowPeerConfig *peers, size_t count) {
    Preferences prefs;
    if (!prefs.begin(kNvsPeerNamespace, false)) {
        return false;
    }

    prefs.clear();
    uint8_t safeCount = static_cast<uint8_t>((count > EspNowCanService::kMaxTrustedPeers)
                                                 ? EspNowCanService::kMaxTrustedPeers
                                                 : count);
    prefs.putUChar(kNvsKeyPeerCount, safeCount);
    for (uint8_t i = 0; i < safeCount; ++i) {
        char mKey[8] = {0};
        char kKey[8] = {0};
        snprintf(mKey, sizeof(mKey), "m%u", static_cast<unsigned>(i));
        snprintf(kKey, sizeof(kKey), "k%u", static_cast<unsigned>(i));
        prefs.putBytes(mKey, peers[i].mac, CAN_MAC_LEN);
        prefs.putBytes(kKey, peers[i].lmk, CAN_KEY_LEN);
    }
    prefs.end();
    return true;
}

void EspNowSecurityHelper::appendUniquePeer(EspNowPeerConfig *peers,
                                            size_t &count,
                                            size_t maxPeers,
                                            const uint8_t mac[CAN_MAC_LEN],
                                            const uint8_t lmk[CAN_KEY_LEN],
                                            bool encrypt) {
    if (peers == nullptr || !isNonZeroUnicastMac(mac)) {
        return;
    }
    for (size_t i = 0; i < count; ++i) {
        if (memcmp(peers[i].mac, mac, CAN_MAC_LEN) == 0) {
            memcpy(peers[i].lmk, lmk, CAN_KEY_LEN);
            peers[i].encrypt = encrypt;
            return;
        }
    }
    if (count < maxPeers) {
        memcpy(peers[count].mac, mac, CAN_MAC_LEN);
        memcpy(peers[count].lmk, lmk, CAN_KEY_LEN);
        peers[count].encrypt = encrypt;
        count++;
    }
}

bool EspNowSecurityHelper::beginSecuredNode(EspNowCanService &espNow,
                                            CanNodeRole role,
                                            uint8_t channel,
                                            wifi_power_t txPower) {
    static const uint8_t kPmk[CAN_KEY_LEN] = ENV_ESPNOW_PMK_BYTES;
    static const uint8_t kHmacKey[CAN_KEY_LEN] = ENV_ESPNOW_HMAC_KEY_BYTES;

    EspNowSecurityConfig secCfg = {};
    secCfg.enabled = (ENV_ESPNOW_SECURITY_STRICT != 0);
    memcpy(secCfg.pmk, kPmk, CAN_KEY_LEN);
    memcpy(secCfg.hmacKey, kHmacKey, CAN_KEY_LEN);
    secCfg.senderRole = role;
    secCfg.sessionEpoch = nextBootEpochFromNvs();

    EspNowPeerConfig peers[EspNowCanService::kMaxTrustedPeers] = {};
    size_t peerCount = 0;

    if (role == CanNodeRole::CAN_READER || role == CanNodeRole::CAN_SIMULATOR) {
        #if ENV_MAC_DASHBOARD_OLED_VALID
        static const uint8_t kLmkOled[CAN_KEY_LEN] = ENV_ESPNOW_LMK_OLED_BYTES;
        const uint8_t macOled[CAN_MAC_LEN] = ENV_MAC_DASHBOARD_OLED_BYTES;
        appendUniquePeer(peers, peerCount, EspNowCanService::kMaxTrustedPeers, macOled, kLmkOled, true);
        #endif
        #if ENV_MAC_DASHBOARD_S3_VALID
        static const uint8_t kLmkS3[CAN_KEY_LEN] = ENV_ESPNOW_LMK_S3_BYTES;
        const uint8_t macS3[CAN_MAC_LEN] = ENV_MAC_DASHBOARD_S3_BYTES;
        appendUniquePeer(peers, peerCount, EspNowCanService::kMaxTrustedPeers, macS3, kLmkS3, true);
        #endif
    } else if (role == CanNodeRole::DISPLAY_OLED || role == CanNodeRole::DISPLAY_S3) {
        #if ENV_MAC_CAN_READER_VALID
        static const uint8_t kLmkReader[CAN_KEY_LEN] = ENV_ESPNOW_LMK_READER_BYTES;
        const uint8_t macReader[CAN_MAC_LEN] = ENV_MAC_CAN_READER_BYTES;
        appendUniquePeer(peers, peerCount, EspNowCanService::kMaxTrustedPeers, macReader, kLmkReader, true);
        #endif
        #if ENV_MAC_CAN_SIM_VALID
        static const uint8_t kLmkSim[CAN_KEY_LEN] = ENV_ESPNOW_LMK_SIM_BYTES;
        const uint8_t macSim[CAN_MAC_LEN] = ENV_MAC_CAN_SIM_BYTES;
        appendUniquePeer(peers, peerCount, EspNowCanService::kMaxTrustedPeers, macSim, kLmkSim, true);
        #endif
    }

    // Hợp nhất thêm các Peer đã ghép nối động lưu trong NVS
    EspNowPeerConfig nvsPeers[EspNowCanService::kMaxTrustedPeers] = {};
    size_t nvsCount = loadNvsPeers(nvsPeers, EspNowCanService::kMaxTrustedPeers);
    for (size_t i = 0; i < nvsCount; ++i) {
        appendUniquePeer(peers, peerCount, EspNowCanService::kMaxTrustedPeers,
                         nvsPeers[i].mac, nvsPeers[i].lmk, nvsPeers[i].encrypt);
    }

    bool ok = espNow.beginSecured(secCfg, peers, peerCount, channel, txPower);

    uint8_t localMac[CAN_MAC_LEN] = {};
    char macStr[18] = "00:00:00:00:00:00";
    if (espNow.getLocalMac(localMac)) {
        formatMac(localMac, macStr, sizeof(macStr));
    }

    if (!ok) {
        LOG_E(TAG, "Khoi tao ESP-NOW bao mat that bai! Local STA MAC: %s", macStr);
        return false;
    }

    LOG_I(TAG, "Local STA MAC: %s | Mode=%s | Epoch=%lu | TrustedPeers=%u",
          macStr,
          secCfg.enabled ? "AES-128-CCMP+HMAC" : "OPEN-DEBUG",
          static_cast<unsigned long>(secCfg.sessionEpoch),
          static_cast<unsigned>(espNow.getTrustedPeerCount()));

    if (secCfg.enabled && espNow.getTrustedPeerCount() == 0) {
        LOG_W(TAG, "Chua co Peer tin cay! Dien MAC '%s' vao .env hoac dung lenh 'peer add <MAC>'.", macStr);
    }

    return true;
}

void EspNowSecurityHelper::printSecurityStatus(const EspNowCanService &espNow) {
    uint8_t localMac[CAN_MAC_LEN] = {};
    char macStr[18] = "00:00:00:00:00:00";
    if (espNow.getLocalMac(localMac)) {
        formatMac(localMac, macStr, sizeof(macStr));
    }

    LOG_I(TAG, "[SEC] LocalMAC=%s | Strict=%s | Peers=%u | TX=%lu Fail=%lu | RX=%lu Drop=%lu | Untrusted=%lu AuthFail=%lu Replay=%lu",
          macStr,
          espNow.isSecurityEnabled() ? "ON" : "OFF",
          static_cast<unsigned>(espNow.getTrustedPeerCount()),
          static_cast<unsigned long>(espNow.getPacketsSent()),
          static_cast<unsigned long>(espNow.getPacketsFailed()),
          static_cast<unsigned long>(espNow.getPacketsReceived()),
          static_cast<unsigned long>(espNow.getPacketsDropped()),
          static_cast<unsigned long>(espNow.getPacketsUntrustedMac()),
          static_cast<unsigned long>(espNow.getPacketsAuthFailed()),
          static_cast<unsigned long>(espNow.getPacketsReplayRejected()));

    size_t count = espNow.getTrustedPeerCount();
    for (size_t i = 0; i < count; ++i) {
        uint8_t pMac[CAN_MAC_LEN] = {};
        bool hasSession = false;
        bool backedOff = false;
        if (espNow.getTrustedPeerInfo(i, pMac, &hasSession, &backedOff)) {
            char pStr[18] = {};
            formatMac(pMac, pStr, sizeof(pStr));
            LOG_I(TAG, "  Peer[%u]: %s | Session=%s | TX=%s",
                  static_cast<unsigned>(i),
                  pStr,
                  hasSession ? "ACTIVE" : "WAIT",
                  backedOff ? "BACKOFF(OFFLINE)" : "ONLINE");
        }
    }
}

bool EspNowSecurityHelper::handleSerialCommand(EspNowCanService &espNow, const char *cmd) {
    if (cmd == nullptr || cmd[0] == '\0') {
        return false;
    }

    if (strcmp(cmd, "mac") == 0) {
        uint8_t localMac[CAN_MAC_LEN] = {};
        char macStr[18] = "00:00:00:00:00:00";
        if (espNow.getLocalMac(localMac)) {
            formatMac(localMac, macStr, sizeof(macStr));
        }
        LOG_I(TAG, "Local STA MAC: %s", macStr);
        return true;
    }

    if (strcmp(cmd, "secstat") == 0 || strcmp(cmd, "peer list") == 0) {
        printSecurityStatus(espNow);
        return true;
    }

    if (strcmp(cmd, "peer clear") == 0) {
        EspNowPeerConfig empty[1] = {};
        saveNvsPeers(empty, 0);
        LOG_I(TAG, "Da xoa danh sach Peer dong trong NVS (khoi dong lai de ap dung chi con Peer trong .env).");
        return true;
    }

    if (strncmp(cmd, "peer add ", 9) == 0) {
        char copy[96] = {};
        strncpy(copy, cmd + 9, sizeof(copy) - 1);
        char *macTok = strtok(copy, " ");
        char *lmkTok = strtok(nullptr, " ");

        uint8_t mac[CAN_MAC_LEN] = {};
        if (!parseMacString(macTok, mac)) {
            LOG_W(TAG, "Cu phap: peer add <AA:BB:CC:DD:EE:FF> [32_hex_lmk]");
            return true;
        }

        uint8_t lmk[CAN_KEY_LEN] = ENV_ESPNOW_LMK_BYTES;
        if (lmkTok != nullptr && !parseHex16String(lmkTok, lmk)) {
            LOG_W(TAG, "LMK phai dung 32 ky tu hex (16 bytes).");
            return true;
        }

        if (!espNow.addTrustedPeer(mac, lmk, espNow.isSecurityEnabled())) {
            LOG_E(TAG, "Them Peer that bai (toi da %u peer hoac driver loi).",
                  static_cast<unsigned>(EspNowCanService::kMaxTrustedPeers));
            return true;
        }

        EspNowPeerConfig nvsPeers[EspNowCanService::kMaxTrustedPeers] = {};
        size_t nvsCount = loadNvsPeers(nvsPeers, EspNowCanService::kMaxTrustedPeers);
        appendUniquePeer(nvsPeers, nvsCount, EspNowCanService::kMaxTrustedPeers, mac, lmk, true);
        saveNvsPeers(nvsPeers, nvsCount);

        char macStr[18] = {};
        formatMac(mac, macStr, sizeof(macStr));
        LOG_I(TAG, "Da them & luu NVS Peer tin cay: %s", macStr);
        return true;
    }

    if (strncmp(cmd, "peer del ", 9) == 0) {
        uint8_t mac[CAN_MAC_LEN] = {};
        if (!parseMacString(cmd + 9, mac)) {
            LOG_W(TAG, "Cu phap: peer del <AA:BB:CC:DD:EE:FF>");
            return true;
        }
        espNow.removeTrustedPeer(mac);

        EspNowPeerConfig nvsPeers[EspNowCanService::kMaxTrustedPeers] = {};
        size_t nvsCount = loadNvsPeers(nvsPeers, EspNowCanService::kMaxTrustedPeers);
        size_t writeIdx = 0;
        for (size_t i = 0; i < nvsCount; ++i) {
            if (memcmp(nvsPeers[i].mac, mac, CAN_MAC_LEN) != 0) {
                nvsPeers[writeIdx++] = nvsPeers[i];
            }
        }
        saveNvsPeers(nvsPeers, writeIdx);

        char macStr[18] = {};
        formatMac(mac, macStr, sizeof(macStr));
        LOG_I(TAG, "Da xoa Peer: %s", macStr);
        return true;
    }

    return false;
}

bool EspNowSecurityHelper::isClearDtcAllowedByEnv() {
    return (ENV_ESPNOW_ALLOW_CLEAR_DTC != 0);
}

bool EspNowSecurityHelper::isAllowedRemoteCanCommand(const CanFrame &frame, bool allowClearDtc) {
    if (frame.dlc > CAN_MAX_DLC || frame.rtr) {
        return false;
    }
    // Ngăn chặn xóa lỗi (OBD-II Mode 0x04 hoặc UDS ClearDiagnosticInformation 0x14) nếu chính sách tắt
    if (!allowClearDtc && frame.dlc >= 2) {
        uint8_t serviceId = frame.data[1];
        if (serviceId == 0x04 || serviceId == 0x14) {
            return false;
        }
    }
    return true;
}
