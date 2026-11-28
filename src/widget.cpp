#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <gdiplus.h>
#include <algorithm>
#include <thread>
#include <mutex>
#include <cmath>
#include <map>
#include "readings.h"
#include "settings.h"
#include "language.h"
#include "tray_resources.h"
#include <roapi.h>
#include "qk_info.h"
void checkBatteryLevels(const DeviceList&);
int checkNotificationCenter();
using namespace Gdiplus;

namespace {
constexpr wchar_t className[]=L"PeripheralBatteryStrip.Window.1";
constexpr wchar_t dockClass[]=L"BatteryStrip.Taskbar.Readings";
constexpr int width=208,height=32,cell=69;
constexpr UINT trayEvent=WM_APP+1, ready=WM_APP+2, reveal=WM_APP+3;
const wchar_t* categoryName(int kind) {
    if(kind==0)return Localize(L"Mouse",L"Мышь");
    if(kind==1)return Localize(L"Headphones",L"Наушники");
    return Localize(L"Keyboard",L"Клавиатура");
}
const wchar_t* windowTitle() {return Localize(L"Device batteries",L"Заряд устройств");}
const wchar_t* pinnedOffline() {return Localize(L"Pinned · device disconnected",L"Закреплено · устройство отключено");}
HWND window, dock;
bool iconAdded=false, light=false;
NOTIFYICONDATAW tray{};
UINT shellRestart;
Readings current{};
DeviceList devices,pending;
struct UsbSample { Reading reading; ULONGLONG time; };
std::map<std::wstring,UsbSample> usbSamples;
std::mutex lock;
std::thread worker;
bool busy=false, loaded=false;
float scale=1;


void icon(Graphics &g,int which,Color color) {
    Pen p(color,1.45f);p.SetLineCap(LineCapRound,LineCapRound,DashCapRound);
    if (which==0) {
        GraphicsPath path;
        path.AddArc(4,1,13,15,180,180);path.AddArc(4,6,13,15,0,180);path.CloseFigure();
        g.DrawPath(&p,&path);g.DrawLine(&p,10.5f,4.f,10.5f,8.f);
    } else if(which==1) {
        g.DrawArc(&p,1,2,19,19,180,180);
        g.DrawLine(&p,1,11,1,16);g.DrawLine(&p,20,11,20,16);
        g.DrawRectangle(&p,2,11,4,8);g.DrawRectangle(&p,15,11,4,8);
    } else {
        GraphicsPath k;k.AddArc(0,4,5,5,180,90);k.AddArc(17,4,5,5,270,90);
        k.AddArc(17,13,5,5,0,90);k.AddArc(0,13,5,5,90,90);k.CloseFigure();g.DrawPath(&p,&k);
        SolidBrush b(color);
        for (int row=0;row<2;row++) for(int col=0;col<4;col++)
            g.FillRectangle(&b,3.5f+4.2f*col,7.f+3.f*row,1.8f,1.25f);
        g.DrawLine(&p,7,14,15,14);
    }
}
void paintStrip(Graphics &g,const Readings &values,bool hasData,float factor) {
    g.ScaleTransform(factor,factor);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    // Alpha 1 keeps the gaps clickable while letting the taskbar material show through.
    g.Clear(Color(1,0,0,0));
    SolidBrush bright(light?Color(255,24,24,24):Color(255,250,250,250));
    SolidBrush muted(light?Color(255,95,95,95):Color(255,177,175,182));
    Font text(L"Segoe UI",13,FontStyleRegular,UnitPixel);
    StringFormat fmt(StringFormat::GenericTypographic());
    fmt.SetLineAlignment(StringAlignmentCenter);
    const REAL midline=height*.5f;
    const REAL glyphScale=.84f;
    const REAL iconCenters[]={11.f,10.5f,11.f};
    for(int i=0;i<3;i++) {
        const auto &v=values[i];int x=3+i*cell;
        auto state=g.Save();
        g.TranslateTransform((REAL)x,midline-.5f-glyphScale*iconCenters[i]);
        g.ScaleTransform(glyphScale,glyphScale);
        Color color=v.percent<0 ? Color(255,162,156,174) : v.percent<=15 ? Color(255,255,163,127) : (light?Color(255,40,40,40):Color(255,230,230,235));
        icon(g,i,color);g.Restore(state);
        std::wstring value=v.percent<0 ? (hasData?L"—":L"…") : std::to_wstring(v.percent)+L"%";
        g.DrawString(value.c_str(),-1,&text,RectF((REAL)x+24.f,0,45,(REAL)height),&fmt,v.percent<0?&muted:&bright);
        if(v.charging) {
            const REAL left=x+18.f;
            SolidBrush green(light?Color(255,0,119,50):Color(255,164,244,174));
            PointF bolt[]={{left+4,2},{left,8},{left+3,8},
                           {left+1,12},{left+7,6},{left+4,6}};
            g.FillPolygon(&green,bolt,6);
        }
    }
}
int px(int a){return int(std::lround(a*scale));}
bool renderDock() {
    if(!dock)return false;
    const int w=px(width),h=px(height);
    BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth=w;info.bmiHeader.biHeight=-h;info.bmiHeader.biPlanes=1;
    info.bmiHeader.biBitCount=32;info.bmiHeader.biCompression=BI_RGB;
    HDC dc=CreateCompatibleDC(nullptr);
    if(!dc)return false;
    void *pixels=nullptr;
    HBITMAP bmp=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&pixels,nullptr,0);
    if(!bmp){DeleteDC(dc);return false;}
    auto old=SelectObject(dc,bmp);
    {
        Bitmap surface(w,h,w*4,PixelFormat32bppPARGB,(BYTE*)pixels);
        Graphics g(&surface);
        paintStrip(g,current,loaded,scale);
    }
    POINT src{};SIZE size{w,h};BLENDFUNCTION blend{AC_SRC_OVER,0,255,AC_SRC_ALPHA};
    bool ok=UpdateLayeredWindow(dock,nullptr,nullptr,&size,dc,&src,0,&blend,ULW_ALPHA)!=FALSE;
    SelectObject(dc,old);DeleteObject(bmp);DeleteDC(dc);
    return ok;
}
void fallbackIcon(bool need){
    if(need && !iconAdded)iconAdded=Shell_NotifyIconW(NIM_ADD,&tray)!=FALSE;
    if(!need && iconAdded){Shell_NotifyIconW(NIM_DELETE,&tray);iconAdded=false;}
}
void place(){
    HWND shell=FindWindowW(L"Shell_TrayWnd",nullptr);
    HWND notify=shell?FindWindowExW(shell,nullptr,L"TrayNotifyWnd",nullptr):nullptr;
    RECT trayRect{},client{};
    if(!notify || !GetWindowRect(notify,&trayRect) || !GetClientRect(shell,&client)){
        if(dock)ShowWindow(dock,SW_HIDE);
        fallbackIcon(true);return;
    }
    const float newScale=GetDpiForWindow(shell)/96.f;
    bool repaint=scale!=newScale;
    scale=newScale;
    MapWindowPoints(nullptr,shell,(POINT*)&trayRect,2);
    const int x=trayRect.left-px(width+2),y=trayRect.top+(trayRect.bottom-trayRect.top-px(height))/2;
    RECT buttons{};
    HWND band=FindWindowExW(shell,nullptr,L"ReBarWindow32",nullptr);
    if(band && GetWindowRect(band,&buttons))MapWindowPoints(nullptr,shell,(POINT*)&buttons,2);
    if(x<0 || y<0 || (buttons.right>buttons.left && buttons.left<trayRect.left && buttons.right>x)){
        if(dock)ShowWindow(dock,SW_HIDE);
        fallbackIcon(true);return;
    }
    if(dock && GetParent(dock)!=shell)DestroyWindow(dock);
    if(!dock){
        dock=CreateWindowExW(WS_EX_LAYERED|WS_EX_NOACTIVATE,dockClass,windowTitle(),WS_CHILD,
                             x,y,px(width),px(height),shell,nullptr,GetModuleHandleW(nullptr),nullptr);
        repaint=true;
    }
    if(!dock){fallbackIcon(true);return;}
    DWORD theme=0,bytes=sizeof(theme);
    RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",L"SystemUsesLightTheme",RRF_RT_REG_DWORD,nullptr,&theme,&bytes);
    if(light!=(theme!=0)){light=theme!=0;repaint=true;}
    RECT actual{};GetWindowRect(dock,&actual);MapWindowPoints(nullptr,shell,(POINT*)&actual,2);
    if(actual.left!=x || actual.top!=y || actual.right-actual.left!=px(width) || actual.bottom-actual.top!=px(height) ||
       !IsWindowVisible(dock) || GetWindow(shell,GW_CHILD)!=dock){
        SetWindowPos(dock,HWND_TOP,x,y,px(width),px(height),SWP_NOACTIVATE|SWP_SHOWWINDOW);
        repaint=true;
    }
    if(repaint && !renderDock()){ShowWindow(dock,SW_HIDE);fallbackIcon(true);return;}
    fallbackIcon(false);
}
std::wstring level(const Reading &r) {
    return r.percent<0 ? L"—" : std::to_wstring(r.percent)+L"%" + (r.charging?L" ⚡":L"");
}
void chooseDevices() {
    current={};
    for (int kind=0;kind<3;++kind) {
        const auto pin=pinnedDevice(kind);
        const DeviceSample* chosen=nullptr;
        for (const auto& d:devices) {
            if (d.kind!=kind) continue;
            if (!pin.empty()) {
                if (d.id==pin) {chosen=&d;break;}
            } else {
                if (!chosen) chosen=&d;
                if (d.reading.percent>=0 || d.reading.qkUsb) {chosen=&d;break;}
            }
        }
        if (chosen) current[kind]=chosen->reading;
        else if (!pin.empty()) {
            current[kind].name=DeviceLabelInLanguage(pinnedLabel(kind),UsesRussian());
            current[kind].status=pinnedOffline();
        }
    }
}
void updateTip() {
    std::wstring tip;
    for(int i=0;i<3;i++) tip+=std::wstring(categoryName(i))+L"  "+level(current[i])+(i<2?L"\n":L"");
    wcsncpy_s(tray.szTip,tip.c_str(),_TRUNCATE);
    if(iconAdded)Shell_NotifyIconW(NIM_MODIFY,&tray);
}
void refresh() {
    if(busy) return;
    busy=true;
    worker=std::thread([]{
        auto result=scanDevices();
        { std::lock_guard<std::mutex> guard(lock);pending=std::move(result); }
        PostMessageW(window,ready,0,0);
    });
}
enum class ActionType { pin, threshold, custom };
struct MenuAction { ActionType type; int kind; std::wstring id, label; int percent; };
constexpr UINT firstAction=100;
std::wstring menuText(const std::wstring& raw) {
    std::wstring text;
    for (wchar_t c:raw) {
        if (c==L'&') text.push_back(c);
        text.push_back(c<L' ' ? L' ' : c);
    }
    return text;
}
std::wstring displayName(const DeviceSample& d) {
    std::wstring name=d.reading.name.empty() ? categoryName(d.kind) : d.reading.name;
    if (std::any_of(devices.begin(),devices.end(),[&](const DeviceSample& other){
            return other.kind==d.kind && other.id!=d.id && other.reading.name==d.reading.name;})) {
        unsigned hash=2166136261u;
        for (auto c:d.id) hash=(hash^c)*16777619u;
        wchar_t suffix[12];swprintf_s(suffix,L" · %04X",hash&0xffff);
        name+=suffix;
    }
    return name;
}
void actionItem(HMENU menu,std::vector<MenuAction>& actions, MenuAction action,const std::wstring& text,bool checked=false) {
    UINT id=firstAction+UINT(actions.size());
    actions.push_back(std::move(action));
    AppendMenuW(menu,MF_STRING|(checked?MF_CHECKED:0),id,text.c_str());
}
void addDeviceMenu(HMENU category,std::vector<MenuAction>& actions,const DeviceSample& d,
                   const std::wstring& name,bool pinned,bool offline=false) {
    HMENU device=CreatePopupMenu();
    auto status=d.reading.status;
    if (d.reading.charging) status+=Localize(L" · charging",L" · идёт зарядка");
    if (d.reading.qkUsb) status+=Localize(L" · charging state unavailable",L" · состояние зарядки недоступно");
    AppendMenuW(device,MF_STRING|MF_GRAYED,0,menuText(status).c_str());
    AppendMenuW(device,MF_SEPARATOR,0,nullptr);
    if (pinned) {
        actionItem(device,actions,{ActionType::pin,d.kind,L"",L"",0},Localize(L"Unpin",L"Открепить"));
    } else {
        actionItem(device,actions,{ActionType::pin,d.kind,d.id,name,0},Localize(L"Pin to taskbar",L"Закрепить на панели"));
    }
    const int threshold=lowThreshold(d.id);
    HMENU thresholds=CreatePopupMenu();
    constexpr int presets[]={5,10,15,20,25,30};
    for (int pct:presets)
        actionItem(thresholds,actions,{ActionType::threshold,d.kind,d.id,name,pct},std::to_wstring(pct)+L"%",threshold==pct);
    AppendMenuW(thresholds,MF_SEPARATOR,0,nullptr);
    bool custom=std::find(std::begin(presets),std::end(presets),threshold)==std::end(presets);
    actionItem(thresholds,actions,{ActionType::custom,d.kind,d.id,name,threshold},Localize(L"Custom threshold…",L"Свой порог…"),custom);
    auto caption=Localize(L"Notify below ",L"Уведомлять ниже ")+std::to_wstring(threshold)+L"%";
    AppendMenuW(device,MF_POPUP,(UINT_PTR)thresholds,caption.c_str());
    auto row=menuText(name)+L"   "+(offline ? Localize(L"Disconnected",L"Отключено") : level(d.reading));
    AppendMenuW(category,MF_POPUP|(pinned?MF_CHECKED:0),(UINT_PTR)device,row.c_str());
}
HMENU buildMenu(std::vector<MenuAction>& actions) {
    HMENU menu=CreatePopupMenu();
    for (int i=0;i<3;++i) {
        HMENU category=CreatePopupMenu();
        const auto pin=pinnedDevice(i);
        actionItem(category,actions,{ActionType::pin,i,L"",L"",0},Localize(L"Select automatically",L"Выбирать автоматически"),pin.empty());
        AppendMenuW(category,MF_SEPARATOR,0,nullptr);
        bool present=false, pinPresent=false;
        for (const auto& d:devices) {
            if (d.kind!=i) continue;
            present=true;
            if(d.id==pin) pinPresent=true;
            addDeviceMenu(category,actions,d,displayName(d),d.id==pin);
        }
        if (!pin.empty() && !pinPresent) {
            auto name=DeviceLabelInLanguage(pinnedLabel(i),UsesRussian());
            if (name.empty()) name=categoryName(i);
            DeviceSample offline{i,pin,{name,-1,false,pinnedOffline()}};
            addDeviceMenu(category,actions,offline,name,true,true);
        } else if (!present) {
            AppendMenuW(category,MF_GRAYED,0,loaded?Localize(L"No devices",L"Нет устройств"):Localize(L"Searching for devices…",L"Поиск устройств…"));
        }
        const auto& r=current[i];
        auto row=std::wstring(categoryName(i))+L"   "+level(r)+(r.name.empty()?L"":L"   ·   "+menuText(r.name));
        AppendMenuW(menu,MF_POPUP,(UINT_PTR)category,row.c_str());
    }
    AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
    AppendMenuW(menu,MF_STRING,5,Localize(L"Read QK80 battery over USB…",L"Получить заряд QK80 по USB…"));
    AppendMenuW(menu,MF_STRING|(busy?MF_GRAYED:0),1,Localize(L"Refresh battery levels",L"Обновить заряд"));
    AppendMenuW(menu,MF_STRING,4,Localize(L"Exit",L"Выход"));
    return menu;
}
INT_PTR CALLBACK thresholdDialog(HWND dlg,UINT msg,WPARAM w,LPARAM l) {
    if (msg==WM_INITDIALOG) {
        auto& action=*reinterpret_cast<const MenuAction*>(l);
        SetWindowTextW(dlg,Localize(L"Low battery notification",L"Уведомление о низком заряде"));
        SetDlgItemTextW(dlg,IDC_THRESHOLD_PROMPT,Localize(L"Notify when battery drops below",L"Уведомить, когда заряд ниже"));
        SetDlgItemTextW(dlg,IDOK,Localize(L"Save",L"Сохранить"));
        SetDlgItemTextW(dlg,IDCANCEL,Localize(L"Cancel",L"Отмена"));
        SetDlgItemTextW(dlg,IDC_THRESHOLD_DEVICE,action.label.c_str());
        SetDlgItemInt(dlg,IDC_THRESHOLD_VALUE,action.percent,FALSE);
        SendDlgItemMessageW(dlg,IDC_THRESHOLD_VALUE,EM_SETLIMITTEXT,3,0);
        SendDlgItemMessageW(dlg,IDC_THRESHOLD_VALUE,EM_SETSEL,0,-1);
        return TRUE;
    }
    if (msg==WM_COMMAND && LOWORD(w)==IDOK) {
        BOOL parsed=FALSE;UINT value=GetDlgItemInt(dlg,IDC_THRESHOLD_VALUE,&parsed,FALSE);
        if (parsed && value>=1 && value<=100) EndDialog(dlg,value);
        else {
            MessageBoxW(dlg,Localize(L"Enter a whole number from 1 to 100.",L"Введи целое число от 1 до 100."),Localize(L"Notification threshold",L"Порог уведомления"),MB_OK|MB_ICONINFORMATION);
            SetFocus(GetDlgItem(dlg,IDC_THRESHOLD_VALUE));
        }
        return TRUE;
    }
    if ((msg==WM_COMMAND && LOWORD(w)==IDCANCEL) || msg==WM_CLOSE) {EndDialog(dlg,0);return TRUE;}
    return FALSE;
}
void applyMenuAction(const MenuAction& action) {
    bool saved=false;
    if (action.type==ActionType::pin) {
        saved=setPinnedDevice(action.kind,action.id,action.label);
    } else {
        int value=action.percent;
        if (action.type==ActionType::custom) {
            value=int(DialogBoxParamW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(IDD_LOW_THRESHOLD),
                                      window,thresholdDialog,(LPARAM)&action));
            if (!value) return;
        }
        saved=value>0 && setLowThreshold(action.id,value);
        if (saved) checkBatteryLevels(devices);
    }
    if (!saved) MessageBoxW(window,Localize(L"Unable to save this setting.",L"Не удалось сохранить настройку."),windowTitle(),MB_OK|MB_ICONERROR);
    chooseDevices();updateTip();renderDock();
}
void showMenu(POINT where) {
    std::vector<MenuAction> actions;
    HMENU menu=buildMenu(actions);
    SetForegroundWindow(window);
    UINT command=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTBUTTON,where.x,where.y,0,window,nullptr);
    DestroyMenu(menu);
    if(command>=firstAction && command-firstAction<actions.size()) applyMenuAction(actions[command-firstAction]);
    if(command==1) refresh();
    if(command==4) DestroyWindow(window);
    if(command==5) openKeyboardReader(window);
}
HICON batteryIcon() {
    Bitmap b(32,32,PixelFormat32bppARGB);
    Graphics g(&b);g.SetSmoothingMode(SmoothingModeAntiAlias);g.Clear(Color(0,0,0,0));
    SolidBrush shell(Color(255,52,46,63)),fill(Color(255,189,232,182));
    Pen p(Color(255,232,227,240),2.5f);
    g.FillRectangle(&shell,2,8,25,16);g.DrawRectangle(&p,2,8,25,16);
    g.FillRectangle(&fill,6,12,15,8);g.FillRectangle(&fill,29,13,3,6);
    HICON h{};b.GetHICON(&h);return h;
}
LRESULT CALLBACK dockProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l){
    switch(msg){
    case WM_MOUSEACTIVATE:return MA_NOACTIVATE;
    case WM_LBUTTONUP:
        if(current[2].qkUsb && GET_X_LPARAM(l)>=px(2*cell)){
            openKeyboardReader(window);return 0;
        }
        [[fallthrough]];
    case WM_CONTEXTMENU: {POINT p{};GetCursorPos(&p);showMenu(p);return 0;}
    case WM_NCDESTROY:if(dock==hwnd)dock=nullptr;break;
    }
    return DefWindowProcW(hwnd,msg,w,l);
}
LRESULT CALLBACK proc(HWND hwnd,UINT msg,WPARAM w,LPARAM l) {
    if(shellRestart && msg==shellRestart) {iconAdded=false;place();return 0;}
    switch(msg) {
    case WM_TIMER:if(w==1)refresh();else if(w==2)place();return 0;
    case keyboardReport:{
        auto percent=static_cast<int>(w);
        if(percent<1 || percent>100 || !l)return 0;
        auto id=qkUsbDeviceId(reinterpret_cast<const wchar_t*>(l));
        if(id.empty())return 0;
        SYSTEMTIME t;GetLocalTime(&t);wchar_t stamp[100];
        swprintf_s(stamp,Localize(L"USB · last read at %02u:%02u · Fn + Space",L"USB · последнее чтение в %02u:%02u · Fn + Пробел"),t.wHour,t.wMinute);
        Reading sample{L"QK80 MK2",percent,false,stamp,true};
        usbSamples[id]={sample,GetTickCount64()};
        auto entry=std::find_if(devices.begin(),devices.end(),[&](const auto& d){return d.id==id;});
        if(entry==devices.end()) devices.push_back({2,id,sample});
        else entry->reading=sample;
        chooseDevices();checkBatteryLevels(devices);updateTip();renderDock();return 1;
    }
    case ready:{
        if(worker.joinable())worker.join();
        {std::lock_guard<std::mutex> guard(lock);devices=std::move(pending);}
        for(auto it=usbSamples.begin();it!=usbSamples.end();) {
            auto entry=std::find_if(devices.begin(),devices.end(),[&](const auto& d){return d.id==it->first && d.reading.qkUsb;});
            if(entry==devices.end() || GetTickCount64()-it->second.time>=15*60*1000) it=usbSamples.erase(it);
            else {if(entry->reading.percent<0) entry->reading=it->second.reading;++it;}
        }
        loaded=true;busy=false;chooseDevices();checkBatteryLevels(devices);updateTip();renderDock();return 0;
    }
    case trayEvent:
        if(l==WM_RBUTTONUP || l==WM_LBUTTONUP){POINT p{};GetCursorPos(&p);showMenu(p);}
        return 0;
    case reveal:
        place();
        if(w==1)openKeyboardReader(hwnd);
        return 0;
    case WM_DISPLAYCHANGE:place();return 0;
    case WM_SETTINGCHANGE:place();return 0;
    case WM_DESTROY:KillTimer(hwnd,1);KillTimer(hwnd,2);if(dock)DestroyWindow(dock);fallbackIcon(false);PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(hwnd,msg,w,l);
}
}
int WINAPI wWinMain(HINSTANCE app,HINSTANCE,PWSTR args,int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    GdiplusStartupInput input;ULONG_PTR gdip;
    if(GdiplusStartup(&gdip,&input,nullptr)!=Ok)return 1;
    if(wcscmp(args,L"--check")==0) {
        auto values=scan();
        Bitmap image(width*2,height*2,PixelFormat32bppARGB);
        {Graphics g(&image);paintStrip(g,values,true,2);}
        CLSID png{0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
        return image.Save(L"BatteryStrip-check.png",&png,nullptr)==Ok?0:2;
    }
    HRESULT apartment=RoInitialize(RO_INIT_SINGLETHREADED);
    if(wcscmp(args,L"--check-notifications")==0)return FAILED(apartment)?apartment:checkNotificationCenter();
    HANDLE singleton=CreateMutexW(nullptr,TRUE,L"Local\\PeripheralBatteryStrip.Instance.1");
    bool startReader=wcscmp(args,L"--keyboard")==0;
    if(GetLastError()==ERROR_ALREADY_EXISTS) {
        if(auto old=FindWindowW(className,nullptr)){
            DWORD pid=0;GetWindowThreadProcessId(old,&pid);AllowSetForegroundWindow(pid);
            PostMessageW(old,reveal,startReader?1:0,0);
        }
        return 0;
    }
    WNDCLASSW cls{};cls.lpfnWndProc=proc;cls.hInstance=app;cls.lpszClassName=className;
    cls.hCursor=LoadCursor(nullptr,IDC_ARROW);cls.hIcon=batteryIcon();
    RegisterClassW(&cls);
    WNDCLASSW child=cls;child.lpszClassName=dockClass;child.lpfnWndProc=dockProc;
    RegisterClassW(&child);
    window=CreateWindowExW(WS_EX_TOOLWINDOW,className,windowTitle(),WS_POPUP,0,0,width,height,nullptr,nullptr,app,nullptr);
    if(!window)return 1;
    HDC dc=GetDC(window);scale=GetDeviceCaps(dc,LOGPIXELSX)/96.f;ReleaseDC(window,dc);
    tray.cbSize=sizeof(tray);tray.hWnd=window;tray.uID=1;tray.uFlags=NIF_ICON|NIF_TIP|NIF_MESSAGE;
    tray.hIcon=cls.hIcon;tray.uCallbackMessage=trayEvent;wcscpy_s(tray.szTip,windowTitle());
    shellRestart=RegisterWindowMessageW(L"TaskbarCreated");
    place();SetTimer(window,2,1200,nullptr);
    refresh();SetTimer(window,1,60000,nullptr);
    if(startReader)openKeyboardReader(window);
    MSG msg{};while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}
    if(worker.joinable())worker.join();
    DestroyIcon(cls.hIcon);CloseHandle(singleton);GdiplusShutdown(gdip);return 0;
}
