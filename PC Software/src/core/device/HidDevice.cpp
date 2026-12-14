#include "HidDevice.h"

#include <windows.h>
#include <setupapi.h>
#include <hidsdi.h>
#include <hidpi.h>
#include <hidclass.h>

#include <algorithm>
#include <cstring>

#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "hid.lib")

namespace orbi::core {

namespace {

std::string narrow(const wchar_t* w)
{
    if (!w || !*w)
        return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1)
        return {};
    std::string s(size_t(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
    return s;
}

std::string instanceIdOf(HDEVINFO set, SP_DEVINFO_DATA& did)
{
    DWORD need = 0;
    SetupDiGetDeviceInstanceIdA(set, &did, nullptr, 0, &need);
    if (need == 0)
        return {};
    std::string s(need, '\0');
    if (!SetupDiGetDeviceInstanceIdA(set, &did, s.data(), need, &need))
        return {};
    s.resize(need ? need - 1 : 0);
    return s;
}

}  // namespace

std::vector<HidDeviceInfo> enumerateHidDevices()
{
    std::vector<HidDeviceInfo> out;

    GUID guid{};
    HidD_GetHidGuid(&guid);

    HDEVINFO set = SetupDiGetClassDevsA(&guid, nullptr, nullptr,
                                        DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE)
        return out;

    SP_DEVICE_INTERFACE_DATA ifd{};
    ifd.cbSize = sizeof(ifd);

    for (DWORD i = 0; SetupDiEnumDeviceInterfaces(set, nullptr, &guid, i, &ifd); ++i) {
        DWORD need = 0;
        SetupDiGetDeviceInterfaceDetailA(set, &ifd, nullptr, 0, &need, nullptr);
        if (!need)
            continue;

        std::vector<char> buf(need);
        auto* detail = reinterpret_cast<PSP_DEVICE_INTERFACE_DETAIL_DATA_A>(buf.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_A);

        SP_DEVINFO_DATA did{};
        did.cbSize = sizeof(did);
        if (!SetupDiGetDeviceInterfaceDetailA(set, &ifd, detail, need, &need, &did))
            continue;

        HidDeviceInfo info;
        info.path       = detail->DevicePath;
        info.instanceId = instanceIdOf(set, did);

        // 只查询信息，不需要读写权限
        HANDLE h = CreateFileA(info.path.c_str(), 0,
                               FILE_SHARE_READ | FILE_SHARE_WRITE,
                               nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            out.push_back(std::move(info));   // 路径留着，方便排查
            continue;
        }

        HIDD_ATTRIBUTES attr{};
        attr.Size = sizeof(attr);
        if (HidD_GetAttributes(h, &attr)) {
            info.vid = attr.VendorID;
            info.pid = attr.ProductID;
        }

        wchar_t wbuf[256];
        if (HidD_GetProductString(h, wbuf, sizeof(wbuf)))
            info.product = narrow(wbuf);
        if (HidD_GetManufacturerString(h, wbuf, sizeof(wbuf)))
            info.manufacturer = narrow(wbuf);
        if (HidD_GetSerialNumberString(h, wbuf, sizeof(wbuf)))
            info.serial = narrow(wbuf);

        PHIDP_PREPARSED_DATA pp = nullptr;
        if (HidD_GetPreparsedData(h, &pp) && pp) {
            HIDP_CAPS caps{};
            if (HidP_GetCaps(pp, &caps) == HIDP_STATUS_SUCCESS) {
                info.usagePage           = caps.UsagePage;
                info.usage               = caps.Usage;
                info.inputReportLength   = int(caps.InputReportByteLength);
                info.featureReportLength = int(caps.FeatureReportByteLength);
                info.inputValueCount     = int(caps.NumberInputValueCaps);
                info.inputButtonCount    = int(caps.NumberInputButtonCaps);
            }
            HidD_FreePreparsedData(pp);
        }

        CloseHandle(h);
        out.push_back(std::move(info));
    }

    SetupDiDestroyDeviceInfoList(set);
    return out;
}

bool findMultiAxisDevice(HidDeviceInfo& out)
{
    const auto devices = enumerateHidDevices();
    for (const auto& d : devices) {
        if (d.isOrbiUsb() && d.isMultiAxis() && d.product == "Orbi SpaceMouse" &&
            d.inputReportLength == OrbiFrame::kPacketBytes) {
            out = d;
            return true;
        }
    }
    for (const auto& d : devices) {
        if (!d.isOrbiUsb() && d.isMultiAxis() && d.inputReportLength >= OrbiFrame::kMotionBytes) {
            out = d;
            return true;
        }
    }
    return false;
}

// ------------------------------------------------------------------ HidDevice

HidDevice::~HidDevice()
{
    close();
}

bool HidDevice::open(const HidDeviceInfo& info)
{
    close();

    HANDLE h = CreateFileA(info.path.c_str(),
                           GENERIC_READ,
                           FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING,
                           FILE_FLAG_OVERLAPPED, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return false;

    m_handle    = h;
    m_reportLen = std::max<int>(info.inputReportLength, OrbiFrame::kPacketBytes);  // 缓冲按最大包长来
    m_product   = info.product;
    return true;
}

void HidDevice::close()
{
    stop();
    if (m_handle) {
        CloseHandle(reinterpret_cast<HANDLE>(m_handle));
        m_handle = nullptr;
    }
}

void HidDevice::start(FrameCallback onFrame, StatusCallback onStatus)
{
    if (!m_handle || m_running.load())
        return;

    m_onFrame  = std::move(onFrame);
    m_onStatus = std::move(onStatus);
    m_running.store(true);
    m_thread = std::thread([this] { readLoop(); });
}

void HidDevice::stop()
{
    m_running.store(false);
    if (m_handle)
        CancelIoEx(reinterpret_cast<HANDLE>(m_handle), nullptr);
    if (m_thread.joinable())
        m_thread.join();
}

void HidDevice::readLoop()
{
    HANDLE h  = reinterpret_cast<HANDLE>(m_handle);
    HANDLE ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!ev) {
        m_running.store(false);
        if (m_onStatus) m_onStatus(false, "event creation failed");
        return;
    }

    std::vector<uint8_t> buf(size_t(m_reportLen), 0);
    OrbiFrame frame;

    bool receivedFrame = false;

    while (m_running.load()) {
        OVERLAPPED ov{};
        ov.hEvent = ev;
        ResetEvent(ev);

        DWORD got = 0;
        BOOL ok = ReadFile(h, buf.data(), DWORD(buf.size()), &got, &ov);

        if (!ok) {
            DWORD err = GetLastError();
            if (err != ERROR_IO_PENDING) {
                ++m_errorCount;
                break;
            }
            DWORD wait;
            do {
                wait = WaitForSingleObject(ev, 100);
            } while (wait == WAIT_TIMEOUT && m_running.load());
            if (wait != WAIT_OBJECT_0)
                CancelIoEx(h, &ov);
            if (!GetOverlappedResult(h, &ov, &got, TRUE)) {
                if (m_running.load()) ++m_errorCount;
                break;
            }
        }

        if (!got)
            continue;

        // 单独的按键包（report id 3）：只更新按键，姿态沿用上一帧
        if (buf[0] == OrbiFrame::kButtonReportId) {
            if (frame.parseButtons(buf.data(), int(got)) && m_onFrame)
                m_onFrame(frame);
            continue;
        }

        if (frame.parse(buf.data(), int(got))) {
            if (!receivedFrame && m_onStatus) m_onStatus(true, m_product);
            receivedFrame = true;
            ++m_frameCount;
            if (m_onFrame)
                m_onFrame(frame);
        }
    }

    m_running.store(false);
    CloseHandle(ev);
    if (m_onStatus)
        m_onStatus(false, "disconnected");
}

}  // namespace orbi::core
