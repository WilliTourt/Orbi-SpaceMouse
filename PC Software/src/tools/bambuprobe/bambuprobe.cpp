// ============================================================================
//  OrbiBambuProbe —— 模拟 Bambu Studio 的 3D 鼠标检测，用来验证固件改得对不对
//
//  Bambu（PrusaSlicer 血统）在 Windows 上：
//    · 用 Raw Input 枚举 HID 集合
//    · 只认 VID ∈ {0x046D, 0x256F} 且 PID 在白名单里的设备
//    · 还要 usage_page == 1 且 usage == 8（多轴控制器）
//    · 报文：packet[0]==1 时长度必须是 13（1..6 平移，7..12 旋转），
//            packet[0]==3 是按键包
//  这个工具做同样的事，把结果打出来。
// ============================================================================

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

struct HidCollection
{
    std::wstring path;
    unsigned short vendorId = 0;
    unsigned short productId = 0;
    unsigned short usagePage = 0;
    unsigned short usage = 0;
};

const unsigned short kVendors[] = { 0x046D, 0x256F };

const unsigned short kPids[] = {
    0xC603, 0xC605, 0xC606, 0xC621, 0xC623, 0xC625, 0xC626, 0xC627,
    0xC628, 0xC629, 0xC62B, 0xC640, 0xC62E, 0xC62F, 0xC631, 0xC632,
    0xC633, 0xC635, 0xC636, 0xC63A, 0xC652,
};

bool isVendor(unsigned short vendor)
{
    for (unsigned short candidate : kVendors)
        if (candidate == vendor)
            return true;
    return false;
}

bool isProduct(unsigned short product)
{
    for (unsigned short candidate : kPids)
        if (candidate == product)
            return true;
    return false;
}

const wchar_t* productName(unsigned short pid)
{
    switch (pid) {
        case 0xC603: return L"spacemouse plus XT";
        case 0xC605: return L"cadman";
        case 0xC606: return L"spacemouse classic";
        case 0xC621: return L"spaceball 5000";
        case 0xC623: return L"space traveller";
        case 0xC625: return L"space pilot";
        case 0xC626: return L"space navigator";
        case 0xC627: return L"space explorer";
        case 0xC628: return L"space navigator for notebooks";
        case 0xC629: return L"space pilot pro";
        case 0xC62B: return L"space mouse pro";
        case 0xC62E: return L"spacemouse wireless (USB cable)";
        case 0xC62F: return L"spacemouse wireless receiver";
        case 0xC631: return L"spacemouse pro wireless";
        case 0xC632: return L"spacemouse pro wireless receiver";
        case 0xC633: return L"spacemouse enterprise";
        case 0xC635: return L"spacemouse compact";
        case 0xC636: return L"spacemouse module";
        case 0xC63A: return L"spacemouse wireless (Bluetooth)";
        case 0xC640: return L"nulooq";
        case 0xC652: return L"3Dconnexion universal receiver";
        default:      return L"unknown";
    }
}

std::vector<HidCollection> enumerateHid()
{
    std::vector<HidCollection> result;

    UINT count = 0;
    if (GetRawInputDeviceList(nullptr, &count, sizeof(RAWINPUTDEVICELIST)) != 0 || count == 0)
        return result;

    std::vector<RAWINPUTDEVICELIST> devices(count);
    const UINT got = GetRawInputDeviceList(devices.data(), &count, sizeof(RAWINPUTDEVICELIST));
    if (got == UINT(-1))
        return result;
    devices.resize(got);

    for (const auto& device : devices) {
        if (device.dwType != RIM_TYPEHID)
            continue;

        RID_DEVICE_INFO info{};
        info.cbSize = sizeof(info);
        UINT size = sizeof(info);
        if (GetRawInputDeviceInfoW(device.hDevice, RIDI_DEVICEINFO, &info, &size) == UINT(-1))
            continue;

        HidCollection collection;
        collection.vendorId  = static_cast<unsigned short>(info.hid.dwVendorId);
        collection.productId = static_cast<unsigned short>(info.hid.dwProductId);
        collection.usagePage = info.hid.usUsagePage;
        collection.usage     = info.hid.usUsage;

        UINT nameLength = 0;
        GetRawInputDeviceInfoW(device.hDevice, RIDI_DEVICENAME, nullptr, &nameLength);
        if (nameLength > 0) {
            std::vector<wchar_t> name(nameLength + 1);
            if (GetRawInputDeviceInfoW(device.hDevice, RIDI_DEVICENAME, name.data(), &nameLength)
                != UINT(-1))
                collection.path = name.data();
        }
        result.push_back(std::move(collection));
    }
    return result;
}

int  g_packets = 0;
bool g_seenMotion = false;
bool g_seenButtons = false;

void dumpPacket(const unsigned char* data, unsigned length)
{
    if (length == 0)
        return;

    ++g_packets;

    // Bambu 只接受 7 或 13 字节的包
    const bool lengthOk = (length == 7 || length == 13);

    if (data[0] == 1 && length == 13) {
        auto axis = [&](int index) {
            int value = data[index] | (data[index + 1] << 8);
            if (value >= 32768)
                value -= 65536;
            return value;
        };
        const double scale = 350.0;
        std::printf("  运动包 %u 字节：平移 %.2f %.2f %.2f  旋转 %.2f %.2f %.2f\n",
                    length,
                    -axis(1) / scale, axis(3) / scale, axis(5) / scale,
                    axis(7) / scale, axis(9) / scale, axis(11) / scale);
        g_seenMotion = true;
    } else if (data[0] == 1 && length == 7) {
        auto axis = [&](int index) {
            int value = data[index] | (data[index + 1] << 8);
            if (value >= 32768)
                value -= 65536;
            return value;
        };
        std::printf("  运动包 7 字节（只有平移）：%.2f %.2f %.2f\n",
                    -axis(1) / 350.0, axis(3) / 350.0, axis(5) / 350.0);
        g_seenMotion = true;
    } else if (data[0] == 3) {
        std::printf("  按键包 %u 字节：", length);
        for (unsigned index = 1; index < length; ++index)
            std::printf(" %02X", data[index]);
        std::printf("\n");
        g_seenButtons = true;
    } else {
        std::printf("  未知包：ID=%u 长度=%u%s\n", data[0], length,
                    lengthOk ? "" : "（Bambu 会丢弃）");
    }
}

LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (message == WM_INPUT) {
        UINT size = 0;
        GetRawInputData(reinterpret_cast<HRAWINPUT>(lparam), RID_INPUT, nullptr, &size,
                        sizeof(RAWINPUTHEADER));
        if (size > 0) {
            std::vector<unsigned char> buffer(size);
            if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lparam), RID_INPUT, buffer.data(), &size,
                                sizeof(RAWINPUTHEADER)) == size) {
                const RAWINPUT* input = reinterpret_cast<const RAWINPUT*>(buffer.data());
                if (input->header.dwType == RIM_TYPEHID) {
                    const unsigned char* data = input->data.hid.bRawData;
                    const unsigned length = input->data.hid.dwSizeHid;
                    dumpPacket(data, length);
                }
            }
        }
        return 0;
    }
    return DefWindowProcW(window, message, wparam, lparam);
}

}  // namespace

int main()
{
    std::printf("=== OrbiBambuProbe：模拟 Bambu Studio 的 3D 鼠标检测 ===\n\n");

    const std::vector<HidCollection> collections = enumerateHid();
    std::printf("枚举到 %zu 个 HID 集合。\n\n", collections.size());

    bool detected = false;
    for (const auto& collection : collections) {
        const bool vendorOk = isVendor(collection.vendorId);
        const bool productOk = isProduct(collection.productId);
        const bool usageOk = (collection.usagePage == 1 && collection.usage == 8);

        std::printf("VID_%04X PID_%04X usage=%u/%u  %s\n",
                    collection.vendorId, collection.productId,
                    collection.usagePage, collection.usage,
                    collection.path.c_str());

        if (vendorOk && productOk && usageOk) {
            detected = true;
            std::printf("  → Bambu 会认这个设备：%ls\n", productName(collection.productId));
        } else if (vendorOk && productOk) {
            std::printf("  → VID/PID 对，但 usage 不是 1/8，Bambu 会跳过\n");
        } else if (usageOk) {
            std::printf("  → usage 对，但 VID/PID 不在白名单（Bambu 需要 0x256F/0x046D）\n");
        }
    }

    if (!detected) {
        std::printf("\n结论：Bambu 不会检测到我们的设备。\n");
        std::printf("需要固件：VID=0x256F、PID=0xC62E（或白名单里的其它型号），"
                    "Usage Page=1、Usage=8，报告长度必须是 7 或 13。\n");
    } else {
        std::printf("\n结论：设备能被 Bambu 识别。下面开始抓包（30 秒，推杆/按键试试）。\n");
    }

    // 注册 Raw Input，抓 30 秒包
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = windowProc;
    windowClass.hInstance = GetModuleHandleW(nullptr);
    windowClass.lpszClassName = L"OrbiBambuProbeWindow";
    RegisterClassExW(&windowClass);

    HWND window = CreateWindowExW(0, L"OrbiBambuProbeWindow", L"probe", 0, 0, 0, 0, 0,
                                  HWND_MESSAGE, nullptr, windowClass.hInstance, nullptr);
    if (!window) {
        std::printf("消息窗口创建失败\n");
        return 1;
    }

    RAWINPUTDEVICE device{};
    device.usUsagePage = 1;
    device.usUsage = 8;
    device.dwFlags = RIDEV_INPUTSINK;
    device.hwndTarget = window;
    if (!RegisterRawInputDevices(&device, 1, sizeof(device))) {
        std::printf("RegisterRawInputDevices 失败：%lu\n", GetLastError());
        return 1;
    }

    std::printf("\n抓包中（30 秒）…\n");
    const DWORD deadline = GetTickCount() + 30000;
    MSG message;
    while (GetTickCount() < deadline) {
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        Sleep(5);
    }

    std::printf("\n共收到 %d 个包：运动=%s 按键=%s\n", g_packets,
                g_seenMotion ? "有" : "无", g_seenButtons ? "有" : "无");

    if (g_packets == 0)
        std::printf("没有任何包。可能设备没连接，或 Usage 不是 1/8。\n");
    else if (!g_seenMotion)
        std::printf("收到包但没有 13 字节运动包，Bambu 会认为设备不动。\n");

    return 0;
}
