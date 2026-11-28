#define NOMINMAX
#include "qk_info.h"
#include "language.h"
#include <cwctype>
#include <algorithm>

namespace {
constexpr wchar_t readerClass[]=L"BatteryStrip.QK80.USB";
HWND reader, hint;
HFONT font;
HANDLE source;
std::string packet;
bool fromQk(HANDLE device){
    if(device && device==source)return true;
    wchar_t name[512]{};UINT n=512;
    if(!device || GetRawInputDeviceInfoW(device,RIDI_DEVICENAME,name,&n)==UINT(-1))return false;
    std::wstring path=name;
    std::transform(path.begin(),path.end(),path.begin(),towlower);
    if(path.find(L"hid#vid_514b&pid_4d02&")==path.npos)return false;
    if (device!=source) packet.clear();
    source=device;
    return true;
}
// Interpret physical US-layout key positions, including when Windows is set to Russian.
char symbol(const RAWKEYBOARD &key){
    if(key.MakeCode==0x0c)return '-';
    UINT vk=MapVirtualKeyExW(key.MakeCode,MAPVK_VSC_TO_VK,GetKeyboardLayout(0));
    if(vk>='0' && vk<='9')return static_cast<char>(vk);
    const char* rows[]={"qwertyuiop","asdfghjkl","zxcvbnm"};
    const int start[]={0x10,0x1e,0x2c};
    for(int i=0;i<3;i++)
        if(key.MakeCode>=start[i] && key.MakeCode<start[i]+strlen(rows[i]))return rows[i][key.MakeCode-start[i]];
    return 0;
}
void finish(HWND hwnd){
    KillTimer(hwnd,1);
    const int percent=usbInfoPercent(packet);packet.clear();
    if(percent<0){
        SetWindowTextW(hint,Localize(L"Couldn't read the response. Release the keys and press Fn + Space again.",
                                     L"Ответ не распознан. Отпусти клавиши и нажми Fn + Пробел ещё раз."));
        return;
    }
    wchar_t devicePath[512]{};UINT count=512;
    if (GetRawInputDeviceInfoW(source,RIDI_DEVICENAME,devicePath,&count)==UINT(-1) ||
        !SendMessageW(GetWindow(hwnd,GW_OWNER),keyboardReport,percent,(LPARAM)devicePath)) {
        SetWindowTextW(hint,Localize(L"BatteryStrip is still looking for the keyboard. Press Fn + Space again in a few seconds.",
                                     L"Панель ещё ищет клавиатуру. Через несколько секунд нажми Fn + Пробел ещё раз."));
        return;
    }
    auto message=Localize(L"The keyboard reported ",L"Клавиатура сообщила ")+std::to_wstring(percent)+
        Localize(L"%. The taskbar has been updated.",L"%. Показание передано в панель.");
    SetWindowTextW(hint,message.c_str());
}
LRESULT CALLBACK readerProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l){
    switch(msg){
    case WM_CREATE:{
        auto dpi=GetDpiForWindow(hwnd);
        font=CreateFontW(-MulDiv(12,dpi,72),0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Segoe UI");
        const auto instructions=Localize(L"Press Fn + Space on your QK80 MK2.\nIf you changed the layout in VIA, press the Info key.",
            L"Нажми Fn + Пробел на QK80 MK2.\nЕсли менял раскладку в VIA, нажми клавишу Info.");
        hint=CreateWindowW(L"STATIC",instructions,WS_CHILD|WS_VISIBLE,0,0,1,1,hwnd,nullptr,nullptr,nullptr);
        SendMessageW(hint,WM_SETFONT,(WPARAM)font,TRUE);
        RAWINPUTDEVICE reg{1,6,0,hwnd};
        if(!RegisterRawInputDevices(&reg,1,sizeof(reg)))
            SetWindowTextW(hint,Localize(L"Windows couldn't open the USB input. Close this window and try again.",
                                         L"Windows не открыла ввод USB. Закрой окно и попробуй ещё раз."));
        return 0;
    }
    case WM_SIZE:{
        int pad=MulDiv(18,GetDpiForWindow(hwnd),96);
        MoveWindow(hint,pad,pad,std::max(1,int(LOWORD(l))-2*pad),std::max(1,int(HIWORD(l))-pad),TRUE);
        return 0;
    }
    case WM_KILLFOCUS:packet.clear();KillTimer(hwnd,1);return 0;
    case WM_INPUT:{
        RAWINPUT in{};UINT n=sizeof(in);
        const auto received=GetRawInputData((HRAWINPUT)l,RID_INPUT,&in,&n,sizeof(RAWINPUTHEADER));
        if(GetForegroundWindow()==hwnd && received!=UINT(-1) && received>=sizeof(RAWINPUTHEADER)+sizeof(RAWKEYBOARD)
           && in.header.dwType==RIM_TYPEKEYBOARD && !(in.data.keyboard.Flags&RI_KEY_BREAK) && fromQk(in.header.hDevice)){
            char c=symbol(in.data.keyboard);
            if(c){
                if(packet.size()>=32)packet.clear();
                packet.push_back(c);
                SetTimer(hwnd,1,300,nullptr);
            }
        }
        break;
    }
    case WM_TIMER:if(w==1){finish(hwnd);return 0;}break;
    case WM_KEYDOWN:if(w==VK_ESCAPE)DestroyWindow(hwnd);return 0;
    case WM_DESTROY:{
        RAWINPUTDEVICE reg{1,6,RIDEV_REMOVE,nullptr};RegisterRawInputDevices(&reg,1,sizeof(reg));
        packet.clear();source=nullptr;reader=nullptr;
        DeleteObject(font);return 0;
    }
    }
    return DefWindowProcW(hwnd,msg,w,l);
}
}
void openKeyboardReader(HWND owner){
    if(reader && IsWindow(reader)){ShowWindow(reader,SW_RESTORE);SetForegroundWindow(reader);SetFocus(reader);return;}
    HINSTANCE app=GetModuleHandleW(nullptr);
    WNDCLASSW cls{};cls.lpfnWndProc=readerProc;cls.hInstance=app;cls.hCursor=LoadCursor(nullptr,IDC_ARROW);
    cls.hbrBackground=GetSysColorBrush(COLOR_BTNFACE);cls.lpszClassName=readerClass;
    RegisterClassW(&cls);
    const auto dpi=GetDpiForWindow(owner);
    MONITORINFO m{sizeof(m)};GetMonitorInfoW(MonitorFromWindow(owner,MONITOR_DEFAULTTONEAREST),&m);
    int width=MulDiv(445,dpi,96),height=MulDiv(150,dpi,96);
    reader=CreateWindowExW(WS_EX_TOPMOST|WS_EX_TOOLWINDOW,readerClass,Localize(L"QK80 MK2 battery over USB",L"Заряд QK80 MK2 по USB"),WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU,
        (m.rcWork.left+m.rcWork.right-width)/2,(m.rcWork.top+m.rcWork.bottom-height)/2,width,height,owner,nullptr,app,nullptr);
    if(reader){ShowWindow(reader,SW_SHOW);SetForegroundWindow(reader);SetFocus(reader);}
}
