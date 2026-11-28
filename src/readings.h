#pragma once
#include "language.h"
#include <string>
#include <array>
#include <vector>
struct Reading {
    std::wstring name;
    int percent = -1;
    bool charging = false;
    std::wstring status = Localize(L"No data",L"Нет данных");
    bool qkUsb = false;
};
using Readings = std::array<Reading, 3>; // mouse, headset, keyboard
struct DeviceSample {
    int kind;
    std::wstring id;
    Reading reading;
};
using DeviceList = std::vector<DeviceSample>;
DeviceList scanDevices(bool diagnostics = false);
std::wstring qkUsbDeviceId(const wchar_t* hidPath);
Readings scan(bool diagnostics = false);
