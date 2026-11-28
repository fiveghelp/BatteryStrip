#pragma once
#include <windows.h>
#include <hidsdi.h>
#include <hidpi.h>
#include "readings.h"

bool transfer(HANDLE, bool, BYTE*, DWORD, DWORD&, DWORD);
void otherPeripheral(const wchar_t* path, const HIDD_ATTRIBUTES&, const HIDP_CAPS&, Readings&);
void otherPeripherals(const wchar_t* path, const HIDD_ATTRIBUTES&, const HIDP_CAPS&,
                      const std::wstring& baseId, DeviceList& output);
