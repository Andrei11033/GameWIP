/// @file precision_touchpad.h
/// @brief Private state and Windows API bindings for Precision Touchpad input.
#pragma once

#include "input/types.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <stop_token>
#include <string>
#include <thread>
#include <vector>

#include <windows.h>

namespace GameWIP::Input::Internal::Backends::PrecisionTouchpad::Win32
{
    struct PrecisionTouchpadApi
    {
        using RegisterWindowFunction = BOOL(WINAPI *)(HWND, BOOL);
        using RegisterThreadFunction = BOOL(WINAPI *)(BOOL);
        using GetPointerInfoFunction = BOOL(WINAPI *)(UINT32, POINTER_INFO *);
        using GetTouchpadInfoFunction = BOOL(WINAPI *)(UINT32, POINTER_TOUCH_INFO *);
        using GetPointerDevicesFunction = BOOL(WINAPI *)(UINT32 *, POINTER_DEVICE_INFO *);

        RegisterWindowFunction registerWindow = nullptr;
        RegisterThreadFunction registerThread = nullptr;
        GetPointerInfoFunction getPointerInfo = nullptr;
        GetTouchpadInfoFunction getTouchpadInfo = nullptr;
        GetPointerDevicesFunction getPointerDevices = nullptr;
        bool windowRegistered = false;
    };

    struct Contact
    {
        std::uint32_t pointerId = 0;
        std::uint32_t slot = 0;
        bool active = false;
        Types::ElementId activeElement{};
        Types::ElementId pointerIdElement{};
        Types::ElementId frameIdElement{};
        Types::ElementId flagsElement{};
        Types::ElementId positionElement{};
        Types::ElementId contactTopLeftElement{};
        Types::ElementId contactBottomRightElement{};
        Types::ElementId orientationElement{};
        Types::ElementId pressureElement{};
    };

    struct Device
    {
        HANDLE nativeDevice = nullptr;
        std::uint32_t slot = 0;
        std::uint32_t maximumContacts = 0;
        std::vector<Contact> contacts{};
    };

    struct DiscoveredDevice
    {
        HANDLE nativeDevice = nullptr;
        std::uint32_t maximumContacts = 0;
        std::string name{};
        std::string devicePath{};
        std::string containerKey{};
    };

    struct State
    {
        bool enabled = false;
        PrecisionTouchpadApi api{};
        std::vector<Device> devices{};
        std::mutex discoveryMutex{};
        std::condition_variable_any discoveryCondition{};
        std::vector<DiscoveredDevice> pendingDevices{};
        std::vector<DiscoveredDevice> readyDevices{};
        std::jthread discoveryWorker{};
        std::uint32_t nextDeviceSlot = 1;
        DWORD discoveryError = ERROR_SUCCESS;
        bool discoveryRequested = false;
        std::atomic_bool discoveryReady = false;
        bool discoveryFailed = false;
    };
} // namespace GameWIP::Input::Internal::Backends::PrecisionTouchpad::Win32
