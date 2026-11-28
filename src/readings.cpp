#define NOMINMAX
#include <windows.h>
#include <setupapi.h>
#include <initguid.h>
#include <devpkey.h>
#include <hidsdi.h>
#include <hidpi.h>
#include <cfgmgr32.h>
#include <bluetoothleapis.h>
#include <vector>
#include <map>
#include <algorithm>
#include <cstdio>
#include "readings.h"
#include "peripherals.h"

struct Set {
    HDEVINFO h;
    ~Set() { if (h != INVALID_HANDLE_VALUE) SetupDiDestroyDeviceInfoList(h); }
};
struct Handle {
    HANDLE h;
    ~Handle() { if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h); }
};
const DEVPROPKEY battery = {{0x104ea319,0x6ee2,0x4701,{0xbd,0x47,0x8d,0xdb,0xf4,0x25,0xbb,0xe5}},2};
constexpr int noLevel = -1;

std::wstring stringProperty(HDEVINFO s, SP_DEVINFO_DATA &d, const DEVPROPKEY &key) {
    wchar_t buf[512] = {};
    DEVPROPTYPE type;
    if (SetupDiGetDevicePropertyW(s,&d,&key,&type,(BYTE*)buf,sizeof(buf),nullptr,0) &&
        type==DEVPROP_TYPE_STRING) return buf;
    return {};
}
static std::wstring containerId(HDEVINFO s,SP_DEVINFO_DATA& d) {
    GUID container{};
    DEVPROPTYPE type;
    if (!SetupDiGetDevicePropertyW(s,&d,&DEVPKEY_Device_ContainerId,&type,(BYTE*)&container,sizeof(container),nullptr,0) ||
        type!=DEVPROP_TYPE_GUID || (container.Data1==0 && container.Data2==0 && container.Data3==0)) return {};
    wchar_t id[40]{};
    StringFromGUID2(container,id,40);
    return id;
}
static std::wstring physicalId(HDEVINFO s,SP_DEVINFO_DATA& d,const wchar_t* path) {
    auto id=containerId(s,d);
    if (!id.empty()) return id;
    // If a driver does not publish a container ID, sibling HID collections
    // normally share a transport-interface parent.
    id=stringProperty(s,d,DEVPKEY_Device_Parent);
    if (id.empty() || id.compare(0,5,L"HTREE")==0) id=path;
    std::transform(id.begin(),id.end(),id.begin(),towlower);
    return id;
}
static std::wstring deviceId(int kind,const std::wstring& id) {
    return std::to_wstring(kind)+L":"+id;
}
std::wstring qkUsbDeviceId(const wchar_t* hidPath) {
    if (!hidPath || !*hidPath) return {};
    Set set{SetupDiCreateDeviceInfoList(nullptr,nullptr)};
    SP_DEVICE_INTERFACE_DATA iface{sizeof(iface)};
    if (set.h==INVALID_HANDLE_VALUE || !SetupDiOpenDeviceInterfaceW(set.h,hidPath,0,&iface)) return {};
    SP_DEVINFO_DATA d{sizeof(d)};
    DWORD bytes=0;
    SetupDiGetDeviceInterfaceDetailW(set.h,&iface,nullptr,0,&bytes,&d);
    if (!bytes || !d.DevInst) return {};
    return deviceId(2,physicalId(set.h,d,hidPath));
}
struct Group {
    int kind=-1, level=-1, priority=0, liveLevel=-1;
    std::wstring name;
    Readings legacy{}, standard{};
    DeviceList vendor;
};
void bluetoothLevels(std::map<std::wstring,Group> &groups) {
    const GUID service={0x180f,0,0x1000,{0x80,0,0,0x80,0x5f,0x9b,0x34,0xfb}};
    Set set{SetupDiGetClassDevsW(&service,nullptr,nullptr,DIGCF_DEVICEINTERFACE|DIGCF_PRESENT)};
    for(DWORD index=0;;++index) {
        SP_DEVICE_INTERFACE_DATA iface{sizeof(iface)};
        if(!SetupDiEnumDeviceInterfaces(set.h,nullptr,&service,index,&iface))break;
        DWORD bytes=0;
        SetupDiGetDeviceInterfaceDetailW(set.h,&iface,nullptr,0,&bytes,nullptr);
        if(!bytes)continue;
        std::vector<BYTE> storage(bytes);
        auto detail=(SP_DEVICE_INTERFACE_DETAIL_DATA_W*)storage.data();detail->cbSize=sizeof(*detail);
        SP_DEVINFO_DATA d{sizeof(d)};
        if(!SetupDiGetDeviceInterfaceDetailW(set.h,&iface,detail,bytes,nullptr,&d))continue;
        auto found=groups.find(containerId(set.h,d));
        if(found==groups.end() || found->second.kind<0)continue;
        auto& group=found->second;
        const int kind=group.kind;
        if(group.liveLevel>=0 || group.legacy[kind].percent>=0 || group.legacy[kind].qkUsb ||
           group.standard[kind].percent>=0 || !group.vendor.empty())continue;
        Handle device{CreateFileW(detail->DevicePath,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr)};
        if(device.h==INVALID_HANDLE_VALUE)continue;
        USHORT count=0;
        BluetoothGATTGetCharacteristics(device.h,nullptr,0,nullptr,&count,0);
        if(!count)continue;
        std::vector<BTH_LE_GATT_CHARACTERISTIC> fields(count);
        if(FAILED(BluetoothGATTGetCharacteristics(device.h,nullptr,count,fields.data(),&count,0)))continue;
        for(auto &field:fields) {
            if(!field.CharacteristicUuid.IsShortUuid || field.CharacteristicUuid.Value.ShortUuid!=0x2a19 || !field.IsReadable)continue;
            BTH_LE_GATT_CHARACTERISTIC_VALUE v{};
            if(SUCCEEDED(BluetoothGATTGetCharacteristicValue(device.h,&field,sizeof(v),&v,nullptr,BLUETOOTH_GATT_FLAG_FORCE_READ_FROM_DEVICE))
                && v.DataSize==1 && v.Data[0]<=100) {
                group.liveLevel=v.Data[0];
                break;
            }
        }
    }
}
std::map<std::wstring,Group> deviceGroups() {
    Set set{SetupDiGetClassDevsW(nullptr,nullptr,nullptr,DIGCF_ALLCLASSES|DIGCF_PRESENT)};
    std::map<std::wstring,Group> groups;
    for (DWORD i=0;;++i) {
        SP_DEVINFO_DATA d{sizeof(d)};
        if (!SetupDiEnumDeviceInfo(set.h,i,&d)) break;
        DEVPROPTYPE t;
        auto key=containerId(set.h,d);
        if (key.empty()) continue;
        auto &g=groups[key];
        auto cls=stringProperty(set.h,d,DEVPKEY_Device_Class);
        int k=-1, priority=0;
        if (cls==L"Mouse") {k=0;priority=1;}
        if (cls==L"Keyboard") {k=2;priority=1;}
        if (cls==L"AudioEndpoint" || cls==L"MEDIA" || cls==L"AudioSink") {k=1;priority=2;}
        auto name=stringProperty(set.h,d,DEVPKEY_Device_FriendlyName);
        auto lower=name;
        std::transform(lower.begin(),lower.end(),lower.begin(),towlower);
        if (lower.find(L"keyboard")!=lower.npos || lower.find(L"клавиат")!=lower.npos) {k=2;priority=3;}
        if (lower.find(L"qk80")!=lower.npos) {k=2;priority=4;}
        if (lower.find(L"mouse")!=lower.npos || lower.find(L"мыш")!=lower.npos) {k=0;priority=3;}
        if (lower.find(L"headset")!=lower.npos || lower.find(L"наушник")!=lower.npos) {k=1;priority=3;}
        if (priority>g.priority) {g.kind=k;g.priority=priority;}
        if (!name.empty() && (g.name.empty() || cls==L"Bluetooth")) g.name=name;
        BYTE percent;
        if (SetupDiGetDevicePropertyW(set.h,&d,&battery,&t,&percent,1,nullptr,0) && t==DEVPROP_TYPE_BYTE && percent<=100)
            g.level=percent;
    }
    return groups;
}

bool transfer(HANDLE h, bool write, BYTE* data, DWORD size, DWORD &done, DWORD timeout) {
    Handle event{CreateEventW(nullptr,TRUE,FALSE,nullptr)};
    OVERLAPPED ov{}; ov.hEvent=event.h;
    BOOL ok=write ? WriteFile(h,data,size,&done,&ov) : ReadFile(h,data,size,&done,&ov);
    if (ok) return true;
    if (GetLastError()!=ERROR_IO_PENDING) return false;
    if (WaitForSingleObject(event.h,timeout)!=WAIT_OBJECT_0) {
        CancelIoEx(h,&ov);
        GetOverlappedResult(h,&ov,&done,TRUE);
        return false;
    }
    return GetOverlappedResult(h,&ov,&done,FALSE)!=FALSE;
}

void headsetLevel(HANDLE h,const HIDP_CAPS &caps, Reading &r) {
    if (caps.OutputReportByteLength!=64 || caps.InputReportByteLength!=64) return;
    BYTE request[64]={0x51,8,0,3,0x1a,0,3,0,4,0x0a};
    DWORD n=0;
    if (!transfer(h,true,request,sizeof(request),n,500) || n!=64) return;
    ULONGLONG end=GetTickCount64()+850;
    while (GetTickCount64()<end) {
        BYTE response[64]{};
        if (!transfer(h,false,response,sizeof(response),n,300)) continue;
        if (n>=13 && response[0]==0x51 && response[1]==0x0b && response[8]==4 && response[10]<=100) {
            r.percent=response[10];r.charging=response[12]==2;
            r.status=L"LIGHTSPEED";
            return;
        }
    }
}

int pulsarPowerRegister(HANDLE h, BYTE reg) {
    BYTE request[65]{};
    request[2]=8;request[3]=reg;request[4]=1;request[63]=BYTE(9+reg);
    if(!HidD_SetFeature(h,request,sizeof(request)))return -1;
    const auto deadline=GetTickCount64()+450;
    do {
        Sleep(45);
        BYTE reply[65]{};
        if(!HidD_GetFeature(h,reply,sizeof(reply)))break;
        if(reply[2]!=8 || reply[3]!=reg || reply[4]!=1)continue;
        if(reply[1]==5)return -1;
        if(reply[1]!=1)continue;
        unsigned sum=0;
        for(int i=1;i<=62;i++)sum+=reply[i];
        if(sum==(reply[63]+256u*reply[64]))return reply[7];
    } while(GetTickCount64()<deadline);
    return -1;
}
void mouseLevel(HANDLE h,const HIDP_CAPS &caps,Reading &r,bool wired,bool diag) {
    if(caps.FeatureReportByteLength!=65)return;
    const int percent=pulsarPowerRegister(h,0x81);
    if(percent<0 || percent>100)return;
    const int power=pulsarPowerRegister(h,0x83);
    if(diag)printf("Pulsar battery=%d power=%d\n",percent,power);
    // This register reports external charging power. At full capacity the cable
    // can remain connected after charging has finished.
    r.percent=percent;r.charging=(power==1 && percent<100);
    r.status=wired?L"USB · Pulsar":Localize(L"Pulsar receiver",L"Приёмник Pulsar");
    if(power==1 && percent==100)r.status+=Localize(L" · fully charged",L" · полностью заряжена");
    else if(power!=0 && power!=1)r.status+=Localize(L" · charging status unavailable",L" · состояние зарядки недоступно");
}

int standardBattery(HANDLE h, PHIDP_PREPARSED_DATA pp, const HIDP_CAPS &caps, const wchar_t* path=nullptr) {
    for (auto kind:{HidP_Feature,HidP_Input}) {
        USHORT count=kind==HidP_Feature ? caps.NumberFeatureValueCaps : caps.NumberInputValueCaps;
        if (!count) continue;
        std::vector<HIDP_VALUE_CAPS> fields(count);
        if (HidP_GetValueCaps(kind,fields.data(),&count,pp)!=HIDP_STATUS_SUCCESS) continue;
        for (auto &f:fields) {
            USAGE usage=f.UsagePage==6 ? 0x20 : 0x66;
            if (f.UsagePage!=6 && f.UsagePage!=0x85) continue;
            if (f.IsRange ? usage<f.Range.UsageMin || usage>f.Range.UsageMax : usage!=f.NotRange.Usage) continue;
            if (f.LogicalMin!=0 || f.LogicalMax<=1) continue;
            std::vector<BYTE> report(kind==HidP_Feature?caps.FeatureReportByteLength:caps.InputReportByteLength);
            if (report.empty()) continue;
            report[0]=f.ReportID;
            BOOL ok=kind==HidP_Feature ? HidD_GetFeature(h,report.data(),(ULONG)report.size()) :
                                         HidD_GetInputReport(h,report.data(),(ULONG)report.size());
            if (!ok && path) {
                Handle reader{CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr)};
                if (reader.h!=INVALID_HANDLE_VALUE) {
                    report[0]=f.ReportID;
                    ok=kind==HidP_Feature ? HidD_GetFeature(reader.h,report.data(),(ULONG)report.size()) :
                                           HidD_GetInputReport(reader.h,report.data(),(ULONG)report.size());
                }
            }
            ULONG value=0;
            if (ok && HidP_GetUsageValue(kind,f.UsagePage,f.LinkCollection,usage,&value,pp,(PCHAR)report.data(),(ULONG)report.size())==HIDP_STATUS_SUCCESS && value<=(ULONG)f.LogicalMax) {
                if (f.UsagePage==0x85) {
                    if (value<=100) return int(value);
                } else {
                    return value==(ULONG)f.LogicalMax ? 100 : std::min(99,MulDiv(value,100,f.LogicalMax));
                }
            }
        }
    }
    return noLevel;
}

DeviceList scanDevices(bool diag) {
    auto groups=deviceGroups();
    GUID g; HidD_GetHidGuid(&g);
    Set set{SetupDiGetClassDevsW(&g,nullptr,nullptr,DIGCF_DEVICEINTERFACE|DIGCF_PRESENT)};
    for (DWORD i=0;;++i) {
        SP_DEVICE_INTERFACE_DATA iface{sizeof(iface)};
        if (!SetupDiEnumDeviceInterfaces(set.h,nullptr,&g,i,&iface)) break;
        DWORD len=0;
        SetupDiGetDeviceInterfaceDetailW(set.h,&iface,nullptr,0,&len,nullptr);
        if (!len) continue;
        std::vector<BYTE> buf(len);
        auto detail=(SP_DEVICE_INTERFACE_DETAIL_DATA_W*)buf.data();
        detail->cbSize=sizeof(*detail);
        SP_DEVINFO_DATA device{sizeof(device)};
        if (!SetupDiGetDeviceInterfaceDetailW(set.h,&iface,detail,len,nullptr,&device)) continue;
        auto path=detail->DevicePath;
        Handle metadata{CreateFileW(path,0,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr)};
        if (metadata.h==INVALID_HANDLE_VALUE) continue;
        HIDD_ATTRIBUTES a{sizeof(a)}; PHIDP_PREPARSED_DATA pp=nullptr; HIDP_CAPS caps{};
        if (!HidD_GetAttributes(metadata.h,&a) || !HidD_GetPreparsedData(metadata.h,&pp)) continue;
        if (HidP_GetCaps(pp,&caps)!=HIDP_STATUS_SUCCESS) {HidD_FreePreparsedData(pp);continue;}
        auto id=physicalId(set.h,device,path);
        auto& group=groups[id];
        bool wired=a.VendorID==0x3710 && (a.ProductID==0x3405 || a.ProductID==0x3406 || a.ProductID==0x3409 || a.ProductID==0x3410);
        bool mouse=wired || a.VendorID==0x3710 && (a.ProductID==0x5403 || a.ProductID==0x5402);
        bool headset=a.VendorID==0x046d && a.ProductID==0x0af7;
        bool keyboard=a.VendorID==0x514b && a.ProductID==0x4d02;
        int slot=mouse ? 0 : headset ? 1 : keyboard ? 2 : -1;
        if (slot>=0) {
            if(diag) printf("%04x:%04x usage %04x:%04x in=%d out=%d feature=%d\n",a.VendorID,a.ProductID,caps.UsagePage,caps.Usage,caps.InputReportByteLength,caps.OutputReportByteLength,caps.FeatureReportByteLength);
            group.kind=slot;
            auto &r=group.legacy[slot];
            if(keyboard && wcsstr(path,L"&mi_"))r.qkUsb=true;
            if (r.percent<0 || (wired && caps.UsagePage==0xffff && caps.FeatureReportByteLength==65)) {
                r.name=mouse ? L"Pulsar" : headset ? L"Logitech PRO X 2 LIGHTSPEED" : L"QK80 MK2";
                if (keyboard) r.status=r.qkUsb ? Localize(L"USB · click the keyboard icon",L"USB · нажми на значок клавиатуры") :
                    Localize(L"Bluetooth · waiting for battery level",L"Bluetooth · ожидание заряда");
                else r.status=Localize(L"Receiver connected · no response",L"Приёмник подключён · нет ответа");
                int level=standardBattery(metadata.h,pp,caps);
                if (level>=0) {r.percent=level;r.status=L"HID";}
                else if ((mouse && wcsstr(path,L"&mi_03") && caps.UsagePage>=0xff00) || (headset && caps.UsagePage==0xffa0 && caps.Usage==1)) {
                    Handle io{CreateFileW(path,GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,FILE_FLAG_OVERLAPPED,nullptr)};
                    if (io.h!=INVALID_HANDLE_VALUE) {
                        if (mouse) mouseLevel(io.h,caps,r,wired,diag); else headsetLevel(io.h,caps,r);
                    } else if(diag) printf("open error %lu\n",GetLastError());
                }
            }
        } else {
            otherPeripherals(path,a,caps,id,group.vendor);
            if ((caps.UsagePage>=0xff00 || caps.UsagePage==0x06 || caps.UsagePage==0x85 || caps.UsagePage==0x0c || caps.UsagePage==0x0b ||
                (caps.UsagePage==1 && (caps.Usage==2 || caps.Usage==6)))) {
                int kind=group.kind;
                if (caps.UsagePage==1) kind=caps.Usage==2 ? 0 : 2;
                if (kind>=0 && group.standard[kind].percent<0) {
                    int level=standardBattery(metadata.h,pp,caps,path);
                    if (level>=0) {
                        wchar_t product[128]{};
                        std::wstring name=group.name;
                        if (HidD_GetProductString(metadata.h,product,sizeof(product)) && product[0]) name=product;
                        group.standard[kind]={name,level,false,Localize(L"HID · device battery level",L"HID · заряд устройства")};
                    }
                }
            }
        }
        HidD_FreePreparsedData(pp);
    }
    bluetoothLevels(groups);
    // Earlier tiers win automatic selection; IDs within a tier are stable
    // even when SetupAPI changes the enumeration order after a reconnect.
    std::array<DeviceList,6> tiers;
    for (auto& [id,group]:groups) {
        for (int kind=0;kind<3;++kind) {
            auto& legacy=group.legacy[kind];
            auto& standard=group.standard[kind];
            if (legacy.percent>=0 || legacy.qkUsb) {
                tiers[0].push_back({kind,deviceId(kind,id),legacy});
                continue;
            }
            std::map<std::wstring,Reading> vendor;
            for (const auto& sample:group.vendor) {
                if (sample.kind!=kind || sample.reading.percent<0) continue;
                auto& best=vendor[sample.id];
                if (best.percent<0 || sample.reading.charging) best=sample.reading;
            }
            if (!vendor.empty()) {
                for (const auto& [subId,reading]:vendor) tiers[1].push_back({kind,deviceId(kind,subId),reading});
                continue;
            }
            if (standard.percent>=0) {
                tiers[2].push_back({kind,deviceId(kind,id),standard});
                continue;
            }
            if (group.vendor.empty() && kind==group.kind && (group.liveLevel>=0 || group.level>=0)) {
                const bool live=group.liveLevel>=0;
                std::wstring name=legacy.name.empty() ? group.name : legacy.name;
                Reading r{name,live ? group.liveLevel : group.level,false,live ? L"Bluetooth LE" :
                    Localize(L"Last reading from Windows",L"Последнее значение Windows")};
                tiers[live?3:4].push_back({kind,deviceId(kind,id),r});
            } else if (!legacy.name.empty()) {
                tiers[5].push_back({kind,deviceId(kind,id),legacy});
            }
        }
    }
    DeviceList result;
    for (auto& tier:tiers) for (auto& sample:tier) result.push_back(std::move(sample));
    return result;
}
Readings scan(bool diag) {
    Readings values{};
    std::array<bool,3> selected{};
    for (const auto& sample:scanDevices(diag)) {
        if (selected[sample.kind]) continue;
        values[sample.kind]=sample.reading;
        selected[sample.kind]=true;
    }
    return values;
}
