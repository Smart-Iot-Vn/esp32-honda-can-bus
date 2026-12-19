#pragma once

#include <Arduino.h>
#include <EspHondaCanBus.h>

/**
 * @brief Cầu nối cấu hình bảo mật ESP-NOW dùng chung từ `.env` và NVS cho cả 4 node.
 */
class EspNowSecurityHelper {
public:
    static bool beginSecuredNode(EspNowCanService &espNow,
                                 CanNodeRole role,
                                 uint8_t channel,
                                 wifi_power_t txPower);

    // Trả về true nếu lệnh Serial thuộc nhóm bảo mật/peer (đã xử lý xong)
    static bool handleSerialCommand(EspNowCanService &espNow, const char *cmd);

    static bool isClearDtcAllowedByEnv();
    static bool isAllowedRemoteCanCommand(const CanFrame &frame, bool allowClearDtc);
    static void formatMac(const uint8_t mac[CAN_MAC_LEN], char *outBuf, size_t outSize);
    static bool parseMacString(const char *str, uint8_t outMac[CAN_MAC_LEN]);
    static bool parseHex16String(const char *str, uint8_t outKey[CAN_KEY_LEN]);

private:
    static uint32_t nextBootEpochFromNvs();
    static size_t loadNvsPeers(EspNowPeerConfig *outPeers, size_t maxPeers);
    static bool saveNvsPeers(const EspNowPeerConfig *peers, size_t count);
    static void appendUniquePeer(EspNowPeerConfig *peers,
                                 size_t &count,
                                 size_t maxPeers,
                                 const uint8_t mac[CAN_MAC_LEN],
                                 const uint8_t lmk[CAN_KEY_LEN],
                                 bool encrypt);
    static void printSecurityStatus(const EspNowCanService &espNow);
};
