#include "settings.h"
#include <windows.h>
#include <vector>

namespace {
constexpr wchar_t pinsKey[]=L"Software\\BatteryStrip\\Pins";
constexpr wchar_t thresholdsKey[]=L"Software\\BatteryStrip\\Thresholds";
constexpr const wchar_t* kinds[]={L"Mouse",L"Headset",L"Keyboard"};

std::wstring readPin(int kind,bool label) {
    if(kind<0 || kind>=3)return {};
    DWORD bytes=0;
    if(RegGetValueW(HKEY_CURRENT_USER,pinsKey,kinds[kind],RRF_RT_REG_MULTI_SZ,nullptr,nullptr,&bytes)!=ERROR_SUCCESS ||
        bytes<3*sizeof(wchar_t) || bytes>128*1024 || bytes%sizeof(wchar_t))return {};
    // One value keeps the identity and display name together if a write is interrupted.
    std::vector<wchar_t> pair(bytes/sizeof(wchar_t)+2,0);
    if(RegGetValueW(HKEY_CURRENT_USER,pinsKey,kinds[kind],RRF_RT_REG_MULTI_SZ,nullptr,pair.data(),&bytes)!=ERROR_SUCCESS)return {};
    auto displayName=pair.data()+wcslen(pair.data())+1;
    return label && *displayName ? displayName : pair.data();
}
bool erase(const wchar_t* key,const wchar_t* name) {
    auto error=RegDeleteKeyValueW(HKEY_CURRENT_USER,key,name);
    return error==ERROR_SUCCESS || error==ERROR_FILE_NOT_FOUND || error==ERROR_PATH_NOT_FOUND;
}
}

std::wstring pinnedDevice(int kind){return readPin(kind,false);}
std::wstring pinnedLabel(int kind){return readPin(kind,true);}
bool setPinnedDevice(int kind,const std::wstring& id,const std::wstring& label) {
    if(kind<0 || kind>=3)return false;
    if(id.empty())return erase(pinsKey,kinds[kind]);
    std::wstring pair=id;
    pair.push_back(0);
    pair.append(label.empty()?id:label);
    pair.push_back(0);
    return RegSetKeyValueW(HKEY_CURRENT_USER,pinsKey,kinds[kind],REG_MULTI_SZ,pair.c_str(),
                           DWORD((pair.size()+1)*sizeof(wchar_t)))==ERROR_SUCCESS;
}
int lowThreshold(const std::wstring& id) {
    DWORD percent=0,bytes=sizeof(percent);
    if(id.empty() || RegGetValueW(HKEY_CURRENT_USER,thresholdsKey,id.c_str(),RRF_RT_REG_DWORD,nullptr,&percent,&bytes)!=ERROR_SUCCESS ||
       percent<1 || percent>100)return defaultLowThreshold;
    return int(percent);
}
bool setLowThreshold(const std::wstring& id,int percent) {
    if(id.empty() || percent<1 || percent>100)return false;
    if(percent==defaultLowThreshold)return erase(thresholdsKey,id.c_str());
    DWORD value=percent;
    return RegSetKeyValueW(HKEY_CURRENT_USER,thresholdsKey,id.c_str(),REG_DWORD,&value,sizeof(value))==ERROR_SUCCESS;
}
