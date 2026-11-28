#define NOMINMAX
#include "peripherals.h"
#include <algorithm>
#include <array>
#include <vector>

namespace {
struct HidHandle {
    HANDLE h;
    explicit HidHandle(const wchar_t* path, DWORD flags = 0, DWORD access = GENERIC_READ | GENERIC_WRITE) :
        h(CreateFileW(path, access, FILE_SHARE_READ | FILE_SHARE_WRITE,
                      nullptr, OPEN_EXISTING, flags, nullptr)) {}
    ~HidHandle() { if (h != INVALID_HANDLE_VALUE) CloseHandle(h); }
};

struct WlModel { USHORT wired, receiver; const wchar_t* name; };
// Connection IDs from the WLMOUSE Hub model catalog. Shared receivers have a separate entry below.
constexpr WlModel wlModels[] = {
    {0xa864,0,L"WLmouse HUAN"}, {0xa859,0,L"WLmouse HUAN M"},
    {0xa867,0xa866,L"WLmouse Beast Miao"}, {0xa873,0xa872,L"WLmouse Strider"},
    {0xa875,0xa874,L"WLmouse Ying"}, {0xa879,0xa878,L"WLmouse Sword X"},
    {0xa886,0xa885,L"WLmouse Beast X Mini"}, {0xa869,0xa868,L"WLmouse Beast X Mini Pro"},
    {0xa881,0xa880,L"WLmouse Beast X Max"}, {0xa884,0xa883,L"WLmouse Beast X"},
    {0xa871,0xa870,L"WLmouse Beast X Pro"}, {0xa861,0xa860,L"WLmouse Beast G"},
    {0xa857,0xa856,L"WLmouse Beast X V2"}
};
using WlFrame = std::array<BYTE,65>;
bool wlReply(const WlFrame& p, const WlFrame& query) {
    return p[0]==0 && p[1]==0xa1 && p[3]==query[3] && p[4]==query[4] &&
           p[5]==query[5] && p[6]==query[6];
}
bool wlQuery(HANDLE h, WlFrame request, WlFrame& reply) {
    if (!HidD_SetFeature(h,request.data(),ULONG(request.size()))) return false;
    for (int i=0;i<12;++i) {
        Sleep(35);
        reply.fill(0);
        if (HidD_GetFeature(h,reply.data(),ULONG(reply.size())) && wlReply(reply,request)) return true;
    }
    return false;
}
void wlMouse(const wchar_t* path, USHORT pid, Reading& value) {
    const bool shared=pid==0xa882 || pid==0xa863;
    const wchar_t* name=shared ? L"WLmouse" : pid==0xa887 ? L"WLmouse Beast X" : nullptr;
    bool wired=false;
    for (const auto& model : wlModels) {
        if (pid && (pid==model.wired || pid==model.receiver)) { name=model.name; wired=pid==model.wired; break; }
    }
    if (!name || (value.percent>=0 && !(wired && value.name.compare(0,7,L"WLmouse")==0))) return;
    HidHandle io(path);
    if (io.h==INVALID_HANDLE_VALUE) return;
    WlFrame reply{};
    if (!wlQuery(io.h,{0,0,0,2,2,0,0x83},reply) || reply[7]>1 || reply[8]>100) return;
    int level=reply[8];
    bool charging=reply[7]==1;
    if (shared && wlQuery(io.h,{0,0,0,1,6,0,0x8b,2},reply)) {
        USHORT paired=USHORT(reply[11]<<8 | reply[12]);
        for (const auto& model : wlModels) if (paired==model.wired) {name=model.name;break;}
    }
    value={name,level,charging,wired ? L"USB · WLmouse" : Localize(L"WLmouse receiver",L"Приёмник WLmouse")};
}

struct RazerModel {
    USHORT pid;
    BYTE transaction;
    int slot;
    const wchar_t* name;
};
constexpr RazerModel razerModels[] = {
    {0x007a,0xff,0,L"Razer Viper Ultimate"}, {0x007b,0xff,0,L"Razer Viper Ultimate"},
    {0x00a5,0x1f,0,L"Razer Viper V2 Pro"}, {0x00a6,0x1f,0,L"Razer Viper V2 Pro"},
    {0x007c,0x3f,0,L"Razer DeathAdder V2 Pro"}, {0x007d,0x3f,0,L"Razer DeathAdder V2 Pro"},
    {0x0086,0x1f,0,L"Razer Basilisk Ultimate"}, {0x0088,0x1f,0,L"Razer Basilisk Ultimate"},
    {0x0094,0x1f,0,L"Razer Orochi V2"},
    {0x025c,0x9f,2,L"Razer BlackWidow V3 Pro"}, {0x025a,0x3f,2,L"Razer BlackWidow V3 Pro"},
    {0x0271,0x9f,2,L"Razer BlackWidow V3 Mini HyperSpeed"}, {0x0258,0x1f,2,L"Razer BlackWidow V3 Mini HyperSpeed"},
    {0x02ba,0x9f,2,L"Razer BlackWidow V4 Mini HyperSpeed"}, {0x02b9,0x1f,2,L"Razer BlackWidow V4 Mini HyperSpeed"},
    {0x0290,0x9f,2,L"Razer DeathStalker V2 Pro"}, {0x0292,0x1f,2,L"Razer DeathStalker V2 Pro"},
    {0x0296,0x9f,2,L"Razer DeathStalker V2 Pro TKL"}, {0x0298,0x1f,2,L"Razer DeathStalker V2 Pro TKL"},
    {0x02d5,0x9f,2,L"Razer BlackWidow V4 Tenkeyless HyperSpeed"}, {0x02d7,0x1f,2,L"Razer BlackWidow V4 Tenkeyless HyperSpeed"}
};

// OpenRazer power commands. Windows prefixes the 90-byte feature data with report ID zero.
int razerValue(HANDLE h, BYTE transaction, BYTE command) {
    BYTE query[91]{};
    query[2] = transaction;
    query[6] = 2;
    query[7] = 7;
    query[8] = command;
    query[89] = query[6] ^ query[7] ^ query[8];
    if (!HidD_SetFeature(h, query, sizeof(query))) return -1;
    for (int attempt = 0; attempt < 3; ++attempt) {
        Sleep(60);
        BYTE reply[91]{};
        if (!HidD_GetFeature(h, reply, sizeof(reply))) return -1;
        if (reply[0] || reply[7] != 7 || reply[8] != command || reply[1] == 1) continue;
        if (reply[1] != 2 || reply[6] < 2) return -1;
        return reply[10];
    }
    return -1;
}

template<class Accept>
bool exchange(HANDLE h, std::vector<BYTE>& query, DWORD inputSize, Accept accept, DWORD timeout=500) {
    DWORD count = 0;
    if (!transfer(h,true,query.data(),DWORD(query.size()),count,300) || count != query.size()) return false;
    std::vector<BYTE> reply(inputSize);
    const auto end = GetTickCount64() + timeout;
    for (;;) {
        const auto now = GetTickCount64();
        if (now >= end || !transfer(h,false,reply.data(),inputSize,count,DWORD(end-now))) return false;
        int result = accept(reply.data(),count);
        if (result != 0) return result > 0;
    }
}

struct MouseModel {
    USHORT vid, pid;
    const wchar_t* name;
    bool wired;
};
// Only these receivers and cable IDs use the CompX power-details command.
constexpr MouseModel compxMice[] = {
    {0x3554,0xf505,L"VGN Dragonfly 4K",false}, {0x3554,0xf506,L"VGN Dragonfly 4K",true},
    {0x373b,0x1085,L"VXE R1 SE+",false}, {0x3554,0xf58f,L"VXE R1 SE+",true},
    {0x3554,0xf58a,L"VXE R1 Pro / Pro Max",false}, {0x3554,0xf58c,L"VXE R1 Pro / Pro Max",true},
    {0x373b,0x1273,L"VXE R1 Pro / Pro Max",true},
    {0x373b,0x101a,L"ATK X1 Pro",false}, {0x373b,0x101b,L"ATK Fire X 8K",false},
    {0x373b,0x10c9,L"ATK A9 SE",false}, {0x373b,0x11d9,L"ATK A9 Ultimate",false},
    {0x373b,0x11b6,L"ATK A9 Ultimate",true},
    {0x3554,0xf5f7,L"Scyrox",false}, {0x3554,0xf5f6,L"Scyrox",true},
    {0x3554,0xf508,L"Pulsar X2 V2 Mini",false}, {0x3554,0xf507,L"Pulsar X2 V2 Mini",true},
    {0x3710,0x5406,L"Pulsar X2 CrazyLight Mini",false}, {0x3710,0x3414,L"Pulsar X2 CrazyLight Mini",true}
};
void compxMouse(const wchar_t* path, const HIDD_ATTRIBUTES& a, const HIDP_CAPS& caps, Reading& value) {
    if (caps.UsagePage!=0xff02 || caps.Usage!=2 || caps.OutputReportByteLength<17 ||
        caps.InputReportByteLength<17 || caps.OutputReportByteLength>512 || caps.InputReportByteLength>512) return;
    for (const auto& model : compxMice) {
        if (a.VendorID!=model.vid || a.ProductID!=model.pid) continue;
        if (value.percent>=0 && !(model.wired && value.name==model.name)) return;
        HidHandle io(path,FILE_FLAG_OVERLAPPED);
        if (io.h==INVALID_HANDLE_VALUE) return;
        std::vector<BYTE> query(caps.OutputReportByteLength);
        query[0]=8; query[1]=4; query[16]=0x49;
        exchange(io.h,query,caps.InputReportByteLength,[&](const BYTE* p,DWORD n) {
            if (n<17 || p[0]!=8 || p[1]!=4 || p[6]>100 || p[7]>1) return 0;
            unsigned sum=0;
            for (int i=0;i<=16;++i) sum+=p[i];
            if (BYTE(sum)!=0x55 || std::equal(p,p+17,query.begin())) return 0;
            value={model.name,p[6],p[7]==1 && p[6]<100,model.wired ? L"USB · CompX" : Localize(L"CompX receiver",L"Приёмник CompX")};
            return 1;
        });
        return;
    }
}

void mchoseMouse(const wchar_t* path, const HIDD_ATTRIBUTES& a, const HIDP_CAPS& caps, Reading& value) {
    const bool wired=a.VendorID==0x5253 && a.ProductID==0x0031;
    const bool shared=a.VendorID==0x5253 && a.ProductID==0x1020;
    const bool a7=a.VendorID==0x3837 && a.ProductID==0x100b;
    if ((!wired && !shared && !a7) || caps.UsagePage!=0xff01 ||
        (caps.FeatureReportByteLength!=65 && caps.FeatureReportByteLength!=21)) return;
    if (value.percent>=0 && !(wired && value.name==L"MCHOSE M7 Ultra")) return;
    HidHandle io(path);
    if (io.h==INVALID_HANDLE_VALUE) return;
    for (BYTE id : {0x11,0x12}) {
        if (id==0x12 && caps.FeatureReportByteLength<65) continue;
        // Windows HID feature buffers use the collection's maximum report length.
        std::vector<BYTE> query(caps.FeatureReportByteLength);
        std::fill_n(query.begin(),id==0x11 ? 21 : 65,0xff);
        query[0]=id; query[1]=0xf9; // inverted GET_STATUS (06)
        for (int attempt=0;attempt<4;++attempt) {
            if (!HidD_SetFeature(io.h,query.data(),ULONG(query.size()))) break;
            Sleep(120);
            std::vector<BYTE> reply(query.size());
            reply[0]=id;
            if (!HidD_GetFeature(io.h,reply.data(),ULONG(reply.size())) || reply[0]!=id || reply[1]!=0xf9) continue;
            for (size_t i=2;i<13;++i) reply[i]^=0xff;
            USHORT vid=USHORT(reply[2] | reply[3]<<8);
            USHORT model=USHORT(reply[4] | reply[5]<<8);
            if ((vid!=0x5253 && vid!=0x3837) || !model || (wired && model!=0x31) || reply[11]>100 || reply[12]>1) continue;
            const wchar_t* name=a7 ? L"MCHOSE A7 V2" : model==0x31 ? L"MCHOSE M7 Ultra" : Localize(L"MCHOSE mouse",L"Мышь MCHOSE");
            value={name,reply[11],reply[12]==1,wired ? L"USB · MCHOSE" : Localize(L"MCHOSE receiver",L"Приёмник MCHOSE")};
            return;
        }
    }
}

void attackSharkMouse(const wchar_t* path, const HIDD_ATTRIBUTES& a, const HIDP_CAPS& caps, Reading& value) {
    if (value.percent>=0 || a.VendorID!=0x1d57 || a.ProductID!=0xfa60 || caps.UsagePage!=0x000a ||
        caps.Usage!=0 || caps.InputReportByteLength<5 || caps.InputReportByteLength>512) return;
    HidHandle io(path,FILE_FLAG_OVERLAPPED,GENERIC_READ);
    if (io.h==INVALID_HANDLE_VALUE) return;
    std::vector<BYTE> frame(caps.InputReportByteLength);
    const auto end=GetTickCount64()+3000;
    for (;;) {
        const auto now=GetTickCount64();
        DWORD n=0;
        if (now>=end || !transfer(io.h,false,frame.data(),DWORD(frame.size()),n,DWORD(end-now))) return;
        if (n<5 || frame[0]!=3 || frame[1]!=0x10 || frame[2]!=0x40 ||
            (frame[3]!=1 && frame[3]!=3) || frame[4]<1 || frame[4]>10) continue;
        value={L"Attack Shark R1 / X6",frame[4]*10,frame[3]==3,Localize(L"Receiver · 10% increments",L"Приёмник · шаг 10%")};
        return;
    }
}

void evisionKeyboard(const wchar_t* path,const HIDD_ATTRIBUTES& a,const HIDP_CAPS& caps,Reading& value) {
    const bool wired=a.ProductID==0x5055;
    if (a.VendorID!=0x320f || (!wired && a.ProductID!=0x5088) || caps.UsagePage!=0xff1c || caps.Usage!=0x92 ||
        caps.OutputReportByteLength<32 || caps.OutputReportByteLength>64 || caps.InputReportByteLength<10 ||
        caps.InputReportByteLength>64) return;
    HidHandle io(path,FILE_FLAG_OVERLAPPED);
    wchar_t product[128]{};
    if (io.h==INVALID_HANDLE_VALUE || !HidD_GetProductString(io.h,product,sizeof(product))) return;
    std::wstring name=product;
    const std::wstring suffix=L" 2.4G Dongle";
    if (name.size()>suffix.size() && _wcsicmp(name.c_str()+name.size()-suffix.size(),suffix.c_str())==0)
        name.resize(name.size()-suffix.size());
    constexpr const wchar_t* names[]={L"ATK V75X",L"VGN S99",L"VGN V98pro V2",L"VGN V98 PRO",L"VGN N75 PRO",
        L"VGN VXE75 V2",L"VGN VXE75",L"VXE V87",L"VXE V87 RGB"};
    auto found=std::find_if(std::begin(names),std::end(names),[&](const wchar_t* s){return _wcsicmp(name.c_str(),s)==0;});
    if (found==std::end(names) || (value.percent>=0 && !(wired && value.name==*found))) return;
    static USHORT sequence=0;
    if (++sequence==0) ++sequence;
    std::vector<BYTE> query(caps.OutputReportByteLength);
    query[0]=4; query[1]=BYTE(sequence); query[2]=BYTE(sequence>>8); query[3]=0x1a;
    query[4]=(found==std::begin(names)) ? 0 : 6;
    exchange(io.h,query,caps.InputReportByteLength,[&](const BYTE* p,DWORD n) {
        if (n<10 || !std::equal(p,p+4,query.begin()) || p[5] || p[6] || p[8]>100 || p[9]>2) return 0;
        value={*found,p[8],p[9]!=0,wired ? L"USB · Evision" : Localize(L"Evision receiver",L"Приёмник Evision")};
        return 1;
    },2500);
}

void semicoKeyboard(const wchar_t* path,const HIDD_ATTRIBUTES& a,const HIDP_CAPS& caps,Reading& value) {
    if (a.VendorID!=0x1a2c || (a.ProductID!=0x8fff && a.ProductID!=0xa034 && a.ProductID!=0xa036) ||
        caps.UsagePage!=0xff02 || caps.Usage!=2 || !wcsstr(path,L"&mi_00") ||
        caps.OutputReportByteLength!=65 || caps.InputReportByteLength!=65) return;
    const bool receiver=a.ProductID==0x8fff;
    const auto receiverStatus=Localize(L"Semico receiver · battery level only",L"Приёмник Semico · только процент");
    if (value.percent>=0 && (receiver || value.status!=receiverStatus)) return;
    HidHandle io(path,FILE_FLAG_OVERLAPPED);
    if (io.h==INVALID_HANDLE_VALUE) return;
    std::vector<BYTE> query(65);
    const BYTE header[]={0,0xaa,0x55,0xcc,0x33,0x0e};
    std::copy(std::begin(header),std::end(header),query.begin());
    exchange(io.h,query,65,[&](const BYTE* p,DWORD n) {
        if (n<8 || !std::equal(std::begin(header),std::end(header),p)) return 0;
        if (!p[7]) return -1;
        if (p[7]>3 || p[6]>100) return 0;
        const wchar_t* name=receiver ? Localize(L"Attack Shark / AJAZZ keyboard",L"Клавиатура Attack Shark / AJAZZ") :
            a.ProductID==0xa034 ? L"Attack Shark X98" : L"AJAZZ AK820 Max Plus";
        value={name,p[6],false,receiver ? receiverStatus : Localize(L"USB · battery level only",L"USB · только процент")};
        return 1;
    });
}

void mchoseHeadset(const wchar_t* path,const HIDD_ATTRIBUTES& a,const HIDP_CAPS& caps,Reading& value) {
    const bool x9=a.ProductID==0x6045;
    if (value.percent>=0 || a.VendorID!=0x3837 || (!x9 && a.ProductID!=0x6008 && a.ProductID!=0x600a) ||
        (x9 && (caps.UsagePage!=0xff90 || caps.Usage!=1)) ||
        caps.UsagePage<0xff00 || caps.OutputReportByteLength!=64 || caps.InputReportByteLength!=64) return;
    HidHandle io(path,FILE_FLAG_OVERLAPPED);
    if (io.h==INVALID_HANDLE_VALUE) return;
    for (int protocol=x9 ? 1 : 0;protocol<=1;++protocol) {
        std::vector<BYTE> query(64);
        query[0]=0x55;
        if (protocol==0) {query[1]=0xaa;query[2]=1;query[4]=1;query[6]=1;query[7]=0x0b;}
        else {query[1]=0x65;query[2]=1;}
        bool asleep=false;
        bool valid=exchange(io.h,query,64,[&](const BYTE* p,DWORD n) {
            if (n<4 || p[0]!=0x55 || p[1]!=query[1]) return 0;
            int level=-1;
            bool charging=false;
            if (protocol==0) {
                if (n<11 || p[2]!=1 || p[3]>1 || p[4]<3 || 8u+p[4]>n || p[5] || p[6]!=1 || p[7]!=0x0b) return 0;
                BYTE sum=0;
                const size_t check=7u+p[4];
                if (p[3]) for (size_t i=3;i<check;++i) sum^=p[i];
                if (sum!=p[check]) return 0;
                asleep=p[8]==0; level=p[9]&0x7f; charging=(p[9]&0x80)!=0;
            } else {
                asleep=p[3]==26;
                if (!asleep && (p[3]<2 || p[3]>4)) return 0;
                level=p[2]; charging=p[3]==3;
            }
            if (asleep) return -1;
            if (level>100) return 0;
            value={x9 ? L"MCHOSE X9" : L"MCHOSE V9 Turbo+",level,charging,Localize(L"MCHOSE headset",L"Гарнитура MCHOSE")};
            return 1;
        });
        if (valid || asleep) return;
    }
}

void mercuryHeadset(const wchar_t* path,const HIDD_ATTRIBUTES& a,const HIDP_CAPS& caps,Reading& value) {
    if (value.percent>=0 || a.VendorID!=0x373b || a.ProductID!=0x107c || a.VersionNumber!=5 ||
        caps.UsagePage!=0xff22 || caps.Usage!=1 || caps.FeatureReportByteLength!=64 ||
        !wcsstr(path,L"&mi_00&col02")) return;
    HidHandle io(path);
    if (io.h==INVALID_HANDLE_VALUE) return;
    // The battery layout is known only for headset firmware 0007. These are the
    // version, power-structure signature and capacity queries for that revision.
    using Frame=std::array<BYTE,64>;
    constexpr Frame requests[]={
        {0xaa,1},
        {0xaa,3,0,1,4,1,0,0xfe,0x94},
        {0xaa,3,0,1,4,1,0,0xfe,0x78}
    };
    constexpr BYTE version[]={0xaa,1,0,0,0,7};
    constexpr BYTE layout[]={0xaa,3,4,0x5c,0xfe,0,1};
    for (int i=0;i<3;++i) {
        Frame request=requests[i], reply{0xaa};
        if (!HidD_SetFeature(io.h,request.data(),ULONG(request.size()))) return;
        Sleep(300);
        if (!HidD_GetFeature(io.h,reply.data(),ULONG(reply.size()))) return;
        if (i==0 && !std::equal(std::begin(version),std::end(version),reply.begin())) return;
        if (i==1 && !std::equal(std::begin(layout),std::end(layout),reply.begin())) return;
        if (i==2 && reply[0]==0xaa && reply[1]==3 && reply[2]==4 && reply[3]<=100 &&
            !reply[4] && !reply[5] && !reply[6])
            value={L"ATK Mercury I / M1",reply[3],false,Localize(L"ATK receiver · battery level only",L"Приёмник ATK · только процент")};
    }
}

// HID++ 2.0 long report. Match the slot, feature, function and client ID.
using Payload = std::array<BYTE,16>;
struct LogitechDevice {
    HANDLE h;
    BYTE slot;
    bool call(BYTE feature, BYTE function, Payload& result, BYTE arg0 = 0, BYTE arg1 = 0) const {
        BYTE opcode = BYTE(function << 4 | 0x0d);
        std::vector<BYTE> query(20);
        query[0]=0x11; query[1]=slot; query[2]=feature; query[3]=opcode; query[4]=arg0; query[5]=arg1;
        return exchange(h,query,20,[&](const BYTE* p, DWORD n) {
            if (n != 20 || p[0] != 0x11 || p[1] != slot) return 0;
            if (p[2] == 0xff && p[3] == feature && p[4] == opcode) return -1;
            if (p[2] != feature || p[3] != opcode) return 0;
            std::copy_n(p+4,result.size(),result.begin());
            return 1;
        });
    }
    BYTE feature(USHORT id) const {
        Payload response{};
        return call(0,0,response,BYTE(id>>8),BYTE(id)) ? response[0] : 0;
    }
    std::wstring pairedId(const std::wstring& receiver) const {
        const BYTE info=feature(0x0003);
        Payload data{};
        if (info && call(info,0,data)) {
            // DeviceInformation.getDeviceInfo returns the unit ID in bytes 1..4.
            DWORD unit=(DWORD(data[1])<<24)|(DWORD(data[2])<<16)|(DWORD(data[3])<<8)|data[4];
            if (unit && unit!=0xffffffffu) {
                wchar_t hex[9]{};
                swprintf_s(hex,L"%08lX",unit);
                return receiver+L"/unit/"+hex;
            }
        }
        return receiver+L"/slot/"+std::to_wstring(slot);
    }
    std::wstring name(BYTE feature) const {
        Payload data{};
        if (!call(feature,0,data) || !data[0] || data[0]>120) return {};
        const size_t length=data[0];
        std::string utf8;
        while (utf8.size()<length) {
            if (!call(feature,1,data,BYTE(utf8.size()))) return {};
            utf8.append((const char*)data.data(), std::min(data.size(),length-utf8.size()));
        }
        std::wstring name(length,L' ');
        int size=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,utf8.data(),int(length),name.data(),int(length));
        if (!size || name.find(L'\0') != name.npos) return {};
        name.resize(size);
        return name;
    }
    void read(Readings& values) const {
        const BYTE deviceName=feature(0x0005);
        Payload data{};
        if (!deviceName || !call(deviceName,2,data)) return;
        int kind=-1;
        if (data[0]==0 || data[0]==2) kind=2;
        if (data[0]==3 || data[0]==5) kind=0;
        if (kind<0 || values[kind].percent>=0) return;
        BYTE battery=feature(0x1004);
        bool unified=battery!=0;
        if (unified) {
            if (!call(battery,0,data) || !(data[1]&2) || !call(battery,1,data)) return;
        } else {
            battery=feature(0x1000);
            if (!battery || !call(battery,0,data)) return;
            // HID++ 1000 reserves zero for an unknown discharge level.
            if (!data[0] && data[2]!=3) return;
            if (!data[0] && data[2]==3) data[0]=100;
        }
        if (data[0]>100) return;
        bool charging=data[2]==1 || data[2]==2 || (!unified && data[2]==4);
        std::wstring product=name(deviceName);
        if (product.empty()) product=kind==0 ? Localize(L"Logitech mouse",L"Мышь Logitech") :
                                              Localize(L"Logitech keyboard",L"Клавиатура Logitech");
        values[kind]={product,data[0],charging,Localize(L"Logitech receiver · HID++",L"Приёмник Logitech · HID++")};
    }
};

bool headsetData(bool corsair, const BYTE* p, DWORD size, Reading& reading) {
    if (corsair) {
        if (size<5 || p[0]!=0x64 || p[1]!=0 || p[3]!=0xb1 ||
            (p[4]!=1 && p[4]!=2 && p[4]!=4 && p[4]!=5) || (p[2]&0x7f)>100) return false;
        int level=p[2]&0x7f;
        reading={L"Corsair VOID Elite Wireless",level,(p[4]==4 || p[4]==5) && level<100,Localize(L"Corsair receiver",L"Приёмник Corsair")};
    } else {
        if (size<7 || p[0]!=0x51 || p[1]!=2 || p[2]>100) return false;
        reading={L"HyperX Cloud Alpha 2",p[2],bool(p[6]&0x80),Localize(L"HyperX base station",L"Станция HyperX")};
    }
    return true;
}
bool isLogitechReceiver(const HIDD_ATTRIBUTES& a,const HIDP_CAPS& caps) {
    return a.VendorID==0x046d &&
        (a.ProductID==0xc548 || a.ProductID==0xc52b || a.ProductID==0xc532 || a.ProductID==0xc547) &&
        caps.UsagePage==0xff00 && caps.Usage==2 && caps.InputReportByteLength==20 && caps.OutputReportByteLength==20;
}

void singlePeripheral(const wchar_t* path, const HIDD_ATTRIBUTES& a, const HIDP_CAPS& caps, Readings& values) {
    compxMouse(path,a,caps,values[0]);
    mchoseMouse(path,a,caps,values[0]);
    attackSharkMouse(path,a,caps,values[0]);
    evisionKeyboard(path,a,caps,values[2]);
    semicoKeyboard(path,a,caps,values[2]);
    mchoseHeadset(path,a,caps,values[1]);
    mercuryHeadset(path,a,caps,values[1]);
    if (a.VendorID==0x36a7 && caps.UsagePage==0xffff && caps.FeatureReportByteLength==65)
        wlMouse(path,a.ProductID,values[0]);
    if (a.VendorID==0x1532 && caps.FeatureReportByteLength==91) {
        for (const auto& model : razerModels) {
            if (a.ProductID!=model.pid || values[model.slot].percent>=0) continue;
            HidHandle io(path);
            if (io.h==INVALID_HANDLE_VALUE) break;
            int raw=razerValue(io.h,model.transaction,0x80);
            if (raw<0) break;
            int level=raw==255 ? 100 : std::min(99,MulDiv(raw,100,255));
            const int power=razerValue(io.h,model.transaction,0x84);
            values[model.slot]={model.name,level,power==1,L"Razer HID"};
            break;
        }
    }
    bool corsair=a.VendorID==0x1b1c && a.ProductID==0x0a55 && caps.UsagePage==0xffc5 && caps.Usage==1;
    bool hyperx=a.VendorID==0x03f0 && a.ProductID==0x08be && caps.UsagePage==0xff13 && caps.Usage==0xff00;
    if ((!corsair && !hyperx) || values[1].percent>=0 || caps.OutputReportByteLength<2 ||
        caps.OutputReportByteLength>512 || caps.InputReportByteLength<5 || caps.InputReportByteLength>512) return;
    HidHandle io(path,FILE_FLAG_OVERLAPPED);
    if (io.h==INVALID_HANDLE_VALUE) return;
    std::vector<BYTE> query(caps.OutputReportByteLength);
    query[0]=corsair ? 0xc9 : 0x50;
    query[1]=corsair ? 0x64 : 0x02;
    HidD_FlushQueue(io.h);
    exchange(io.h,query,caps.InputReportByteLength,[&](const BYTE* p,DWORD n) {
        return headsetData(corsair,p,n,values[1]) ? 1 : 0;
    });
}

void appendSamples(Readings& readings, const std::wstring& id, DeviceList& output) {
    for (int kind=0; kind<int(readings.size()); ++kind) {
        if (readings[kind].percent>=0)
            output.push_back({kind,id,std::move(readings[kind])});
    }
}
}

void otherPeripherals(const wchar_t* path,const HIDD_ATTRIBUTES& a,const HIDP_CAPS& caps,
                      const std::wstring& baseId,DeviceList& output) {
    if (!isLogitechReceiver(a,caps)) {
        Readings device{};
        singlePeripheral(path,a,caps,device);
        appendSamples(device,baseId,output);
        return;
    }
    HidHandle io(path,FILE_FLAG_OVERLAPPED);
    if (io.h==INVALID_HANDLE_VALUE) return;
    for (BYTE slot=1;slot<=6;++slot) {
        Readings paired{};
        LogitechDevice device{io.h,slot};
        device.read(paired);
        if (paired[0].percent>=0 || paired[2].percent>=0) appendSamples(paired,device.pairedId(baseId),output);
    }
}

void otherPeripheral(const wchar_t* path,const HIDD_ATTRIBUTES& a,const HIDP_CAPS& caps,Readings& values) {
    if (!isLogitechReceiver(a,caps)) {
        singlePeripheral(path,a,caps,values);
        return;
    }
    DeviceList paired;
    otherPeripherals(path,a,caps,L"",paired);
    for (auto& device:paired) {
        if (values[device.kind].percent<0) values[device.kind]=std::move(device.reading);
    }
}
