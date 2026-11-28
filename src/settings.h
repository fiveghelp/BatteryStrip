#pragma once
#include <string>

constexpr int defaultLowThreshold = 10;
std::wstring pinnedDevice(int kind);
std::wstring pinnedLabel(int kind);
bool setPinnedDevice(int kind, const std::wstring& id, const std::wstring& label);
int lowThreshold(const std::wstring& id);
bool setLowThreshold(const std::wstring& id, int percent);
