#pragma once

#include "OrbiFrame.h"

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace orbi::core {

// 一个 HID 接口的静态信息
struct HidDeviceInfo
{
    std::string path;            // 设备接口路径，CreateFile 用
    std::string instanceId;      // HID\...\...
    std::string product;
    std::string manufacturer;
    std::string serial;
    uint16_t    vid = 0;
    uint16_t    pid = 0;
    uint16_t    usagePage = 0;
    uint16_t    usage = 0;
    int         inputReportLength = 0;
    int         featureReportLength = 0;
    int         inputValueCount = 0;
    int         inputButtonCount = 0;

    bool isMultiAxis() const { return usagePage == 0x01 && usage == 0x08; }
    bool isOrbiUsb() const {
        return vid == 0x1209 && pid == 0x3D01 &&
            instanceId.starts_with("HID\\VID_1209&PID_3D01");
    }
};

// 枚举系统上所有 HID 接口。
std::vector<HidDeviceInfo> enumerateHidDevices();

// 找第一个 Multi-axis Controller（Usage 0x01/0x08）。
// 找不到返回 false。
bool findMultiAxisDevice(HidDeviceInfo& out);

// 打开并持续读取的设备对象。
// 读取在内部线程里跑，通过回调把每一帧推出去。
class HidDevice
{
public:
    using FrameCallback  = std::function<void(const OrbiFrame&)>;
    using StatusCallback = std::function<void(bool connected, const std::string& message)>;

    HidDevice() = default;
    ~HidDevice();

    HidDevice(const HidDevice&)            = delete;
    HidDevice& operator=(const HidDevice&) = delete;

    bool open(const HidDeviceInfo& info);
    void close();

    bool isOpen() const { return m_handle != nullptr; }

    // 开始读取。onFrame 在读取线程里调用，注意线程安全。
    void start(FrameCallback onFrame, StatusCallback onStatus = nullptr);
    void stop();

    // 统计
    uint64_t frameCount() const { return m_frameCount.load(); }
    uint64_t errorCount() const { return m_errorCount.load(); }

private:
    void readLoop();

    void*  m_handle = nullptr;   // HANDLE，避免在头文件里拖 windows.h
    int    m_reportLen = 0;
    std::string m_product;

    std::thread       m_thread;
    std::atomic<bool> m_running{false};

    FrameCallback  m_onFrame;
    StatusCallback m_onStatus;

    std::atomic<uint64_t> m_frameCount{0};
    std::atomic<uint64_t> m_errorCount{0};
};

}  // namespace orbi::core
