#define NOMINMAX
#include <windows.h>
#include <shlobj.h>
#include <propkey.h>
#include <propvarutil.h>
#include <winrt/Windows.Data.Xml.Dom.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.Notifications.h>
#include "readings.h"
#include "charge_state.h"
#include "settings.h"
#include <cstdint>

namespace {
using namespace winrt;
using namespace Windows::UI::Notifications;
constexpr wchar_t appId[]=L"BatteryStrip.Peripherals";
constexpr wchar_t stateKey[]=L"Software\\BatteryStrip\\LowBattery";
constexpr wchar_t deviceStateKey[]=L"Software\\BatteryStrip\\DeviceAlerts";
constexpr GUID toastClsid{0x870ad463,0x6ed1,0x49e3,{0xb3,0x51,0x5a,0xb2,0xb8,0x36,0x23,0xc5}};
const wchar_t* categoryLabel(int kind) {
    static constexpr const wchar_t* english[]={L"Mouse",L"Headphones",L"Keyboard"};
    static constexpr const wchar_t* russian[]={L"Мышь",L"Наушники",L"Клавиатура"};
    return Localize(english[kind],russian[kind]);
}
bool registered=false;
HRESULT diagnosticResult=E_FAIL;

void registerSender(){
    if(registered)return;
    check_hresult(SetCurrentProcessExplicitAppUserModelID(appId));
    winrt::com_ptr<IShellLinkW> link;
    check_hresult(CoCreateInstance(CLSID_ShellLink,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(link.put())));
    wchar_t exe[32768]{};
    if(!GetModuleFileNameW(nullptr,exe,32768))throw_last_error();
    check_hresult(link->SetPath(exe));
    auto props=link.as<IPropertyStore>();
    PROPVARIANT id{};id.vt=VT_LPWSTR;id.pwszVal=const_cast<wchar_t*>(appId);
    check_hresult(props->SetValue(PKEY_AppUserModel_ID,id));
    PROPVARIANT cls{};cls.vt=VT_CLSID;cls.puuid=const_cast<GUID*>(&toastClsid);
    check_hresult(props->SetValue(PKEY_AppUserModel_ToastActivatorCLSID,cls));
    check_hresult(props->Commit());
    wchar_t* programs=nullptr;
    check_hresult(SHGetKnownFolderPath(FOLDERID_Programs,KF_FLAG_CREATE,nullptr,&programs));
    auto path=std::wstring(programs)+L"\\BatteryStrip.lnk";CoTaskMemFree(programs);
    check_hresult(link.as<IPersistFile>()->Save(path.c_str(),TRUE));
    SHChangeNotify(SHCNE_UPDATEITEM,SHCNF_PATHW,path.c_str(),nullptr);
    const auto appKey=std::wstring(L"Software\\Classes\\AppUserModelId\\")+appId;
    constexpr wchar_t displayName[]=L"BatteryStrip";
    wchar_t activator[40]{};
    StringFromGUID2(toastClsid,activator,40);
    check_win32(RegSetKeyValueW(HKEY_CURRENT_USER,appKey.c_str(),L"DisplayName",REG_SZ,displayName,sizeof(displayName)));
    check_win32(RegSetKeyValueW(HKEY_CURRENT_USER,appKey.c_str(),L"CustomActivator",REG_SZ,activator,DWORD((wcslen(activator)+1)*sizeof(wchar_t))));
    registered=true;
}
bool notify(const std::wstring& title,const std::wstring& body,const std::wstring& tag,bool check=false){
    const char* step="register";
    try{
        registerSender();
        step="create notifier";
        auto sender=ToastNotificationManager::CreateToastNotifier(appId);
        step="settings";
        try{
            if(sender.Setting()!=NotificationSetting::Enabled){diagnosticResult=HRESULT_FROM_WIN32(ERROR_ACCESS_DISABLED_BY_POLICY);return false;}
        }catch(const hresult_error& e){
            // The per-sender settings entry may only exist after the first toast.
            if(e.code()!=HRESULT_FROM_WIN32(ERROR_NOT_FOUND))throw;
        }
        Windows::Data::Xml::Dom::XmlDocument xml;
        xml.LoadXml(L"<toast><visual><binding template='ToastGeneric'><text/><text/></binding></visual></toast>");
        auto nodes=xml.GetElementsByTagName(L"text");
        nodes.Item(0).AppendChild(xml.CreateTextNode(title));
        nodes.Item(1).AppendChild(xml.CreateTextNode(body));
        ToastNotification toast(xml);toast.Tag(tag);toast.Group(L"power");
        toast.SuppressPopup(check);
        step="show";sender.Show(toast);
        if(check){
            step="history";
            auto history=ToastNotificationManager::History();
            for(int i=0;i<30;i++){
                try{for(auto item:history.GetHistory(appId)){
                    if(item.Group()==L"power" && item.Tag()==tag){
                        history.Remove(tag,L"power",appId);return true;
                    }
                }}catch(const hresult_error& e){if(e.code()!=HRESULT_FROM_WIN32(ERROR_NOT_FOUND))throw;}
                Sleep(100);
            }
            return false;
        }
        return true;
    }catch(const hresult_error& err){
        diagnosticResult=err.code();
        if(check)fprintf(stderr,"BatteryStrip: %s (0x%08x)\n",step,(unsigned)diagnosticResult);
        OutputDebugStringW(err.message().c_str());return false;
    }
}
}

int checkNotificationCenter(){
    return notify(Localize(L"Notification test",L"Проверка уведомлений"),
                  Localize(L"BatteryStrip can send notifications to Windows Notification Center.",L"BatteryStrip подключён к центру уведомлений Windows."),
                  std::to_wstring(GetTickCount64()),true)?0:diagnosticResult;
}
namespace {
std::wstring alertTag(const std::wstring& id,bool low){
    // The Windows toast tag is limited to 16 characters. Retain separate
    // notifications for each device and for low versus full charge.
    uint64_t hash=14695981039346656037ull;
    for(wchar_t ch:id)hash=(hash^static_cast<uint16_t>(ch))*1099511628211ull;
    wchar_t tag[17]{};
    swprintf_s(tag,L"%c%015llx",low?L'L':L'F',static_cast<unsigned long long>(hash&0x0fffffffffffffffull));
    return tag;
}
}
void checkBatteryLevels(const DeviceList &devices){
    for(const auto& sample:devices){
        const auto& d=sample.reading;
        const auto& id=sample.id;
        int i=sample.kind;
        if(i<0 || i>=3 || id.empty() || d.percent<0 || d.percent>100)continue;
        DWORD sent=0,n=sizeof(sent);
        auto key=std::to_wstring(i)+L" "+id;
        auto legacyKey=std::to_wstring(i)+L" "+d.name;
        auto error=RegGetValueW(HKEY_CURRENT_USER,deviceStateKey,key.c_str(),RRF_RT_REG_DWORD,nullptr,&sent,&n);
        bool migrate=false;
        if(error==ERROR_FILE_NOT_FOUND || error==ERROR_PATH_NOT_FOUND){
            auto loadLegacy=[&](){
                n=sizeof(sent);
                return RegGetValueW(HKEY_CURRENT_USER,stateKey,legacyKey.c_str(),RRF_RT_REG_DWORD,nullptr,&sent,&n)==ERROR_SUCCESS;
            };
            migrate=loadLegacy();
            if (!migrate) {
                auto alternate=DeviceLabelInLanguage(d.name,!UsesRussian());
                if (alternate!=d.name) {
                    legacyKey=std::to_wstring(i)+L" "+alternate;
                    migrate=loadLegacy();
                }
            }
        }
        auto state=chargeTransition(sent,d.percent,lowThreshold(id));
        if(state.alert!=ChargeAlert::none){
            bool low=state.alert==ChargeAlert::low;
            const auto category=categoryLabel(i);
            std::wstring name=d.name.empty()?category:d.name;
            auto title=std::wstring(low?Localize(L"Low battery · ",L"Низкий заряд · "):
                                        Localize(L"Fully charged · ",L"Полный заряд · "))+category;
            auto body=low?name+Localize(L" · ",L" — осталось ")+std::to_wstring(d.percent)+Localize(L"% remaining.",L"%."):
                          name+Localize(L" · battery at 100%.",L" — аккумулятор заряжен на 100%.");
            if(!notify(title,body,alertTag(key,low)))continue;
        }
        if(sent==state.flags && !migrate)continue;
        if(RegSetKeyValueW(HKEY_CURRENT_USER,deviceStateKey,key.c_str(),REG_DWORD,&state.flags,sizeof(state.flags))==ERROR_SUCCESS && migrate)
            RegDeleteKeyValueW(HKEY_CURRENT_USER,stateKey,legacyKey.c_str());
    }
}
