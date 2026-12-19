#pragma once

#if defined(ROLE_CAN_SIMULATOR)

#include <Arduino.h>
#include <EspHondaCanBus.h>

/**
 * @brief Mức kịch bản vận hành dùng cho nút BOOT vật lý hoặc lệnh #PRESET.
 */
enum class SimPreset : uint8_t {
    STOPPED = 0, // Bật khóa điện (Key-ON, tắt máy)
    IDLE    = 1, // Nổ cầm chừng (1500 RPM)
    CRUISE  = 2, // Chạy đều 60 km/h
    ACCEL   = 3, // Tăng tốc gắt
    FAULT   = 4  // Kích hoạt lỗi DTC P0115
};

/**
 * @brief Dữ liệu Freeze Frame chụp tại thời điểm phát sinh lỗi DTC.
 */
struct SimFreezeFrame {
    uint16_t rpm;
    uint8_t  speed;
    int16_t  coolantTemp;
    float    throttle;
    uint8_t  mapKpa;
};

/**
 * @brief Mô hình ECU Honda SH350i / OBD-II giả lập dữ liệu CAN Bus (DID 0x0110 & Mode 01/02/03/04/07/22).
 */
class FakeCanEcu {
public:
    static constexpr size_t kDid0110TotalLen   = 59; // 3B header (62 01 10) + 56B payload
    static constexpr size_t kDid0110PayloadLen = 56;
    static constexpr uint32_t kObd11RespId      = 0x7E8UL;
    static constexpr uint32_t kUds29RespId      = 0x18DAF110UL;

    FakeCanEcu();
    ~FakeCanEcu() = default;

    void resetToKeyOn();
    void applyPreset(SimPreset preset);

    // Getters
    bool isEngineRunning() const { return _engineRunning; }
    uint16_t getRpm() const { return _rpm; }
    uint8_t getSpeed() const { return _speed; }
    float getThrottle() const { return _throttle; }
    int16_t getCoolantTemp() const { return _coolantTemp; }
    int16_t getIntakeTemp() const { return _intakeTemp; }
    float getBatteryVoltage() const { return _batteryVoltage; }
    uint8_t getEngineLoad() const { return _engineLoad; }
    uint8_t getMapKpa() const { return _mapKpa; }
    float getTimingAdvance() const { return _timingAdvance; }
    float getFuelTrim() const { return _fuelTrim; }
    float getO2Voltage() const { return _o2Voltage; }
    uint16_t getInjectorRaw() const { return _injectorRaw; }
    uint16_t getDistanceWithMilKm() const { return _distanceWithMilKm; }
    bool isMilActive() const { return _milActive; }
    const char *getActiveDtc() const { return _activeDtc; }

    // Setters
    void setEngineRunning(bool running);
    void setRpm(uint16_t rpm);
    void setSpeed(uint8_t speed);
    void setThrottle(float throttle);
    void setCoolantTemp(int16_t temp);
    void setIntakeTemp(int16_t temp);
    void setBatteryVoltage(float voltage);
    void setEngineLoad(uint8_t load);
    void setMapKpa(uint8_t kpa);
    void setTimingAdvance(float deg);
    void setFuelTrim(float trim);
    void setO2Voltage(float volts);
    void setInjectorRaw(uint16_t inj);
    void setDistanceWithMilKm(uint16_t km);
    void setMil(bool active);
    void setActiveDtc(const char *dtc);
    void clearDtcs();

    /**
     * @brief Xử lý lệnh cấu hình từ Web UI / Serial: "#SET <PARAM> <VAL>"
     * @return true nếu chuỗi bắt đầu bằng "#SET "
     */
    bool handleSetCommand(const char *cmd, char *outFeedback, size_t feedbackSize);

    /**
     * @brief Sinh payload 59 bytes cho Honda UDS DID 0x0110 (62 01 10 + 56B data).
     */
    void buildDid0110IsoTpPayload(uint8_t outBuf[kDid0110TotalLen]) const;

    /**
     * @brief Sinh CAN frame phản hồi OBD-II Mode 01 (Single Frame).
     */
    bool buildObdMode01Frame(uint8_t pid, bool extd, CanFrame &outFrame) const;

    /**
     * @brief Sinh CAN frame phản hồi OBD-II Mode 02 Freeze Frame (Single Frame).
     */
    bool buildObdMode02Frame(uint8_t pid, bool extd, CanFrame &outFrame) const;

    /**
     * @brief Sinh CAN frame phản hồi OBD-II Mode 03 (Stored) hoặc Mode 07 (Pending DTC).
     */
    bool buildObdDtcFrame(uint8_t serviceReq, bool extd, CanFrame &outFrame) const;

    /**
     * @brief Sinh CAN frame phản hồi UDS Mode 0x22 Single-Frame (DID 0xF4xx).
     */
    bool buildUdsSingleFrame(uint16_t did, CanFrame &outFrame) const;

    static const char *presetToString(SimPreset preset);

private:
    void recalculateDerived();
    void captureFreezeFrame();
    void encodeDtcBytes(uint8_t &outB0, uint8_t &outB1) const;

    bool     _engineRunning;
    uint16_t _rpm;
    uint8_t  _speed;
    float    _throttle;
    int16_t  _coolantTemp;
    int16_t  _intakeTemp;
    float    _batteryVoltage;
    uint8_t  _engineLoad;
    uint8_t  _mapKpa;
    float    _timingAdvance;
    float    _fuelTrim;
    float    _o2Voltage;
    uint16_t _injectorRaw;
    bool     _injectorOverridden;
    uint16_t _distanceWithMilKm;
    bool     _milActive;
    char     _activeDtc[8];
    SimFreezeFrame _freezeFrame;
};

#endif // ROLE_CAN_SIMULATOR
