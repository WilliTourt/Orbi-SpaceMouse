#pragma once

#include <cstdint>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// One place for the five task bodies
namespace tasks {

constexpr uint32_t SYS_STACK  = 4096;
constexpr uint32_t KEY_STACK  = 3072;
constexpr uint32_t JOY_STACK  = 6144;   // Motion holds a lot on the stack
constexpr uint32_t LED_STACK  = 3072;
constexpr uint32_t HID_STACK  = 3072;

constexpr UBaseType_t SYS_PRIO = 3;
constexpr UBaseType_t KEY_PRIO = 2;
constexpr UBaseType_t JOY_PRIO = 4;
constexpr UBaseType_t LED_PRIO = 1;
constexpr UBaseType_t HID_PRIO = 2;

constexpr uint32_t KEY_PERIOD_MS = 8;
constexpr uint32_t JOY_PERIOD_MS = 4;
constexpr uint32_t LED_PERIOD_MS = 25;
// constexpr uint32_t HID_PERIOD_MS = 5;
// HID_PERIOD_MS not used anymore. we change hid sending period by _hid.getLinkIntervalMs()

constexpr uint32_t HID_IDLE_PERIOD_MS  = 100; // no link, nobody is listening so slow down
constexpr uint32_t HID_PERIOD_DELAY_MS = 1;   // send a bit slower than the link interval so the stack queue stays empty


// Events for messaging sys
enum class KeyEvent : uint8_t {
    None,
    Key1_Press, Key1_Click, Key1_Double, Key1_Long,
    Key2_Press, Key2_Click, Key2_Double, Key2_Long,
    Both_Long,  // both keys held together, enters pairing
    Both_Download // both keys held even longer, reboots into usb download mode
};

enum class JoystickEvent : uint8_t {
    None,
    Active, Idle,
    CalibOk, CalibFailed
};

enum class HidEvent : uint8_t {
    None,
    Connected, Disconnected, Encrypted,
    TransChangedToUSB, TransChangedToBLE
};

bool start();

} // namespace tasks
