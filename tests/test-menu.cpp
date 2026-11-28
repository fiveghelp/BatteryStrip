#define NOMINMAX
#include <windows.h>
#include <cstdio>
#include <string>
#include <stdexcept>

static int dialogValue=0;
static bool dialogCancelled=false;
static INT_PTR dialogResult=-1;
static int rejectDialogs=0;
static BOOL WINAPI finishTestDialog(HWND,INT_PTR result) {
    dialogResult=result;
    return TRUE;
}
static int WINAPI noteMessage(HWND,LPCWSTR,LPCWSTR,UINT) {
    ++rejectDialogs;
    return IDOK;
}
static INT_PTR WINAPI hiddenThresholdDialog(HINSTANCE h,LPCWSTR resource,HWND parent,DLGPROC callback,LPARAM data);
#define DialogBoxParamW hiddenThresholdDialog
#define EndDialog finishTestDialog
#define MessageBoxW noteMessage
#include "widget.cpp"
#undef MessageBoxW
#undef EndDialog
#undef DialogBoxParamW

static void require(bool passes,const char* message) {
    if (!passes) throw std::runtime_error(message);
}
static INT_PTR WINAPI hiddenThresholdDialog(HINSTANCE h,LPCWSTR resource,HWND parent,DLGPROC callback,LPARAM data) {
    HWND dialog=CreateDialogParamW(h,resource,parent,callback,data);
    require(dialog!=nullptr && !IsWindowVisible(dialog),"hidden threshold resource");
    const auto& action=*reinterpret_cast<const MenuAction*>(data);
    BOOL ok=FALSE;
    int initial=GetDlgItemInt(dialog,IDC_THRESHOLD_VALUE,&ok,FALSE);
    wchar_t label[128]{};
    GetDlgItemTextW(dialog,IDC_THRESHOLD_DEVICE,label,128);
    require(ok && initial==action.percent && action.label==label,"dialog initialization");
    dialogResult=-1;
    if (!dialogCancelled) {
        SetDlgItemInt(dialog,IDC_THRESHOLD_VALUE,0,FALSE);
        SendMessageW(dialog,WM_COMMAND,IDOK,0);
        require(dialogResult==-1 && rejectDialogs==1,"invalid custom threshold rejected");
        SetDlgItemInt(dialog,IDC_THRESHOLD_VALUE,dialogValue,FALSE);
    }
    SendMessageW(dialog,WM_COMMAND,dialogCancelled?IDCANCEL:IDOK,0);
    DestroyWindow(dialog);
    return dialogResult;
}

static int alertChecks=0;
static DeviceList lastChecked;
void checkBatteryLevels(const DeviceList& all) {++alertChecks;lastChecked=all;}
int checkNotificationCenter(){return 0;}
Readings scan(bool){return {};}
DeviceList scanDevices(bool){return {};}
std::wstring qkUsbDeviceId(const wchar_t*){return {};}
void openKeyboardReader(HWND){}

struct TestMenu {
    std::vector<MenuAction> actions;
    HMENU handle=buildMenu(actions);
    ~TestMenu(){if (handle) DestroyMenu(handle);}
    HMENU mice() const {
        auto popup=GetSubMenu(handle,0);
        require(popup!=nullptr,"mouse submenu missing");
        return popup;
    }
    MenuAction command(HMENU menu,int index) const {
        UINT id=GetMenuItemID(menu,index);
        require(id>=firstAction && id-firstAction<actions.size(),"command map mismatch");
        return actions.at(id-firstAction);
    }
    MenuAction threshold(int row,const wchar_t* label) const {
        HMENU submenu=GetSubMenu(GetSubMenu(mice(),row),3);
        require(submenu!=nullptr,"threshold submenu missing");
        for (int i=0;i<GetMenuItemCount(submenu);++i) {
            wchar_t buf[64]{};
            GetMenuStringW(submenu,i,buf,64,MF_BYPOSITION);
            if (wcscmp(buf,label)==0) return command(submenu,i);
        }
        throw std::runtime_error("threshold action missing");
    }
    MenuAction pin(int row) const {return command(GetSubMenu(mice(),row),2);}
};
static bool checked(HMENU m,int pos) {
    return (GetMenuState(m,pos,MF_BYPOSITION)&MF_CHECKED)!=0;
}

static void run() {
    const std::wstring a=L"test/alpha",b=L"test/beta";
    const DeviceSample first{0,a,{L"E & Co",88,false,L"USB"}};
    const DeviceSample second{0,b,{L"E & Co",18,true,L"Bluetooth"}};
    devices={first,second,{2,L"k",{L"Keyboard",70,false,L"USB"}}};
    loaded=true;
    chooseDevices();
    require(current[0].percent==88 && current[2].percent==70,"automatic initial device");
    {
        TestMenu m;
        require(GetMenuItemCount(m.mice())==4 && checked(m.mice(),0),"automatic selection");
        auto pinFirst=m.pin(2),pinSecond=m.pin(3);
        require(pinFirst.id==a && pinSecond.id==b && pinFirst.label!=pinSecond.label,"same-model identities");
        wchar_t row[160]{};
        GetMenuStringW(m.mice(),3,row,160,MF_BYPOSITION);
        require(std::wstring(row).find(L"&&")!=std::wstring::npos,"literal ampersand escaped");
        applyMenuAction(pinSecond);
        require(current[0].percent==18 && current[0].charging,"pin chooses second");
    }
    {
        TestMenu m;
        require(checked(m.mice(),3) && !checked(m.mice(),0),"pin checkmark persists on reopen");
        applyMenuAction(m.threshold(2,L"5%"));
        applyMenuAction(m.threshold(3,L"20%"));
        require(lowThreshold(a)==5 && lowThreshold(b)==20 && pinnedDevice(0)==b,"independent thresholds");
        require(alertChecks==2 && lastChecked.size()==3 && lastChecked[0].id==a,"all devices evaluated");
    }
    {
        TestMenu m;
        auto custom=m.threshold(3,L"Свой порог…");
        require(custom.percent==20,"custom starts from saved threshold");
        dialogValue=37; applyMenuAction(custom);
        require(lowThreshold(b)==37 && lowThreshold(a)==5 && alertChecks==3,"custom threshold saved");
    }
    {
        TestMenu m;
        dialogCancelled=true;applyMenuAction(m.threshold(3,L"Свой порог…"));
        require(lowThreshold(b)==37 && alertChecks==3,"cancel preserves threshold");
    }
    devices.erase(devices.begin()+1);
    chooseDevices();
    require(current[0].percent==-1 && !current[0].name.empty(),"offline pinned device");
    {
        TestMenu m;
        require(GetMenuItemCount(m.mice())==4 && checked(m.mice(),3),"offline menu row");
        require(m.threshold(3,L"Свой порог…").percent==37,"offline threshold");
    }
    devices.insert(devices.begin(),second);
    chooseDevices();
    require(current[0].percent==18,"reconnected pin selected");
    devices.erase(devices.begin());
    {
        TestMenu m;applyMenuAction(m.command(m.mice(),0));
        require(pinnedDevice(0).empty() && current[0].percent==88,"automatic fallback");
        require(lowThreshold(b)==37 && lowThreshold(a)==5 && current[2].percent==70,"other settings preserved");
    }
    require(rejectDialogs==1,"unexpected messages");
}
int main() {
    std::wstring path=L"Software\\BatteryStripMenuTest-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64());
    HKEY isolated=nullptr;DWORD disposition=0;
    if (RegCreateKeyExW(HKEY_CURRENT_USER,path.c_str(),0,nullptr,REG_OPTION_NON_VOLATILE,KEY_ALL_ACCESS,
        nullptr,&isolated,&disposition)!=ERROR_SUCCESS || disposition!=REG_CREATED_NEW_KEY) return 2;
    int code=3;
    if (RegOverridePredefKey(HKEY_CURRENT_USER,isolated)==ERROR_SUCCESS) {
        try {run();code=0;} catch(const std::exception& e) {fprintf(stderr,"%s\n",e.what());code=1;}
        RegOverridePredefKey(HKEY_CURRENT_USER,nullptr);
    }
    RegCloseKey(isolated);
    if (RegDeleteTreeW(HKEY_CURRENT_USER,path.c_str())!=ERROR_SUCCESS) return 4;
    if (!code) puts("Native menu, pin/reconnect/auto, independent presets and custom threshold dialog passed.");
    return code;
}
