#include <windows.h>
#include <string>
#include <cstdio>
#include "settings.h"

int main() {
    // Redirect only this process's HKCU. The running panel and the user's
    // existing settings continue using the normal hive.
    std::wstring testKey=L"Software\\BatteryStripPreferencesTest-"+std::to_wstring(GetCurrentProcessId());
    HKEY isolated=nullptr;
    if(RegCreateKeyExW(HKEY_CURRENT_USER,testKey.c_str(),0,nullptr,REG_OPTION_NON_VOLATILE,KEY_ALL_ACCESS,
                      nullptr,&isolated,nullptr)!=ERROR_SUCCESS)return 2;
    if(RegOverridePredefKey(HKEY_CURRENT_USER,isolated)!=ERROR_SUCCESS) {
        RegCloseKey(isolated); RegDeleteTreeW(HKEY_CURRENT_USER,testKey.c_str()); return 3;
    }
    std::wstring mouse=L"0|sample\\mouse",other=L"0|sample\\other";
    bool ok=pinnedDevice(0).empty() && lowThreshold(mouse)==10 &&
        setPinnedDevice(0,mouse,L"Мышь") && pinnedDevice(0)==mouse && pinnedLabel(0)==L"Мышь" &&
        pinnedDevice(1).empty() && setLowThreshold(mouse,5) && setLowThreshold(other,20) &&
        lowThreshold(mouse)==5 && lowThreshold(other)==20 && !setLowThreshold(mouse,0) &&
        !setLowThreshold(mouse,101) && !setLowThreshold(L"",10) && setLowThreshold(mouse,1) &&
        lowThreshold(mouse)==1 && setLowThreshold(mouse,100) && lowThreshold(mouse)==100 &&
        setLowThreshold(mouse,10) && lowThreshold(mouse)==10 && lowThreshold(other)==20 &&
        setPinnedDevice(0,L"",L"") && pinnedDevice(0).empty() && pinnedLabel(0).empty() &&
        setPinnedDevice(0,L"",L"") && !setPinnedDevice(-1,mouse,L"bad");
    RegOverridePredefKey(HKEY_CURRENT_USER,nullptr); RegCloseKey(isolated);
    if(RegDeleteTreeW(HKEY_CURRENT_USER,testKey.c_str())!=ERROR_SUCCESS)return 4;
    puts(ok?"Preferences round-trip passed.":"Preferences check failed.");
    return ok?0:1;
}
