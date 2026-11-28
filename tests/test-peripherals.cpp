#define NOMINMAX
#ifndef BATTERYSTRIP_LANGUAGE_TEST
#define BATTERYSTRIP_LANGUAGE_TEST
#endif
#include "peripherals.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <vector>

static std::vector<BYTE> sent;
static int level=0, power=0, wlStatus=0xa1, kind=0, unifiedFlags=2;
static bool unrelated=false;
static bool groupedReceiver=false;
static BYTE unitSuffix=0x41;
static std::vector<BYTE> packet;
static bool mockPackets=false, echoSequence=false, badLayout=false;
static int featureWrites=0;
static const wchar_t* productName=L"";
static BOOL productString(HANDLE,void* p,ULONG n) {
    return wcscpy_s((wchar_t*)p,n/sizeof(wchar_t),productName)==0;
}
static HANDLE dummy(LPCWSTR,DWORD,DWORD,LPSECURITY_ATTRIBUTES,DWORD,DWORD,HANDLE) {
    return CreateFileW(L"NUL",GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,0,nullptr);
}
static BOOL sendFeature(HANDLE,void* buffer,ULONG n) {
    BYTE* p=(BYTE*)buffer;
    ++featureWrites;
    sent.assign(p,p+n);
    return TRUE;
}
static BOOL getFeature(HANDLE,void* buffer,ULONG n) {
    BYTE* p=(BYTE*)buffer;
    std::copy(sent.begin(),sent.end(),p);
    if (n==64 && p[0]==0xaa) {
        if (p[1]==1) p[5]=7;
        else {
            assert(p[3]==1 && p[4]==4 && p[5]==1 && !p[6] && p[7]==0xfe);
            BYTE field=p[8];
            assert(field==0x94 || field==0x78);
            p[2]=4;p[3]=field==0x94 ? (badLayout ? 0 : 0x5c) : BYTE(level);
            p[4]=field==0x94 ? 0xfe : 0; p[5]=0;p[6]=field==0x94 ? 1 : 0;
        }
    } else if (p[0]==0x11 || p[0]==0x12) {
        assert(p[1]==0xf9);
        p[2]=0xac;p[3]=0xad;p[4]=0xce;p[5]=0xff;p[11]=BYTE(~level);p[12]=BYTE(~power);
    } else if (n==65) {
        p[1]=BYTE(wlStatus);
        if (p[6]==0x83) { assert(p[3]==2 && p[4]==2 && !p[5]);p[7]=BYTE(power);p[8]=BYTE(level); }
        else {assert(p[6]==0x8b && p[7]==2);p[11]=0xa8;p[12]=0x81;}
    } else {
        assert(n==91 && p[6]==2 && p[7]==7 && p[89]==(2^7^p[8]));
        p[1]=2;p[10]=BYTE(p[8]==0x80 ? level : power);
    }
    return TRUE;
}
#define CreateFileW dummy
#define HidD_SetFeature sendFeature
#define HidD_GetFeature getFeature
#define HidD_GetProductString productString
#define Sleep(ms) ((void)0)
#include "peripherals.cpp"

bool transfer(HANDLE,bool write,BYTE* p,DWORD n,DWORD& done,DWORD) {
    done=n;
    if (write) {sent.assign(p,p+n);return true;}
    if (mockPackets) {
        if (packet.empty()) return false;
        assert(packet.size()<=n);
        done=DWORD(packet.size()); std::copy(packet.begin(),packet.end(),p);packet.clear();
        if (echoSequence) { p[1]=sent[1];p[2]=sent[2]; }
        return true;
    }
    assert(n==20 && sent[0]==0x11);
    std::fill_n(p,n,0);
    std::copy_n(sent.begin(),4,p);
    if (groupedReceiver && sent[1]>3) return true;
    if (unrelated) {p[1]=0x17;unrelated=false;return true;}
    if (p[2]==0) {
        if (groupedReceiver && sent[1]==3 && sent[4]==0 && sent[5]==3) p[4]=10;
        if (sent[4]==0 && sent[5]==5) p[4]=7;
        if (sent[4]==0x10 && sent[5]==4) p[4]=9;
    } else if (p[2]==7) {
        if (p[3]==0x2d) p[4]=groupedReceiver ? (sent[1]==2 ? 0 : 3) : BYTE(kind);
        if (p[3]==0x0d) p[4]=4;
        if (p[3]==0x1d) memcpy(p+4,"Test",4);
    } else if (p[2]==9) {
        if (p[3]==0x0d) p[5]=BYTE(unifiedFlags);
        if (p[3]==0x1d) {p[4]=groupedReceiver ? BYTE(25*sent[1]) : BYTE(level);p[6]=BYTE(power);}
    } else if (p[2]==10) {
        p[5]=0x18;p[6]=0xab;p[7]=0x73;p[8]=unitSuffix;
    }
    return true;
}
int main() {
    for (int language : {0,1}) {
        uiLanguageOverrideForTesting=language;
        Reading headphones;
        assert(headphones.status==(language ? L"Нет данных" : L"No data"));
        const BYTE reply[]={0x64,0,0x8b,0xb1,5};
        assert(headsetData(true,reply,sizeof(reply),headphones));
        assert(headphones.name==L"Corsair VOID Elite Wireless" && headphones.percent==11 && headphones.charging);
        assert(headphones.status==(language ? L"Приёмник Corsair" : L"Corsair receiver"));
    }
    uiLanguageOverrideForTesting=-1;
    HIDD_ATTRIBUTES a{sizeof(a)}; HIDP_CAPS caps{}; Readings r{};
    a.VendorID=0x36a7;a.ProductID=0xa882;caps.UsagePage=0xffff;caps.FeatureReportByteLength=65;
    level=7;power=1;otherPeripheral(L"test",a,caps,r);
    assert(r[0].percent==7 && r[0].charging && r[0].name==L"WLmouse Beast X Max");
    a.ProductID=0xa881;level=100;power=0;otherPeripheral(L"test",a,caps,r);
    assert(r[0].percent==100 && !r[0].charging && r[0].status==L"USB · WLmouse");
    for (int bad : {101,255}) {r={};level=bad;otherPeripheral(L"test",a,caps,r);assert(r[0].percent==-1);}
    r={};level=0;wlStatus=0xa2;otherPeripheral(L"test",a,caps,r);assert(r[0].percent==-1);
    wlStatus=0xa1;otherPeripheral(L"test",a,caps,r);assert(r[0].percent==0);
    r={};a.VendorID=0x1532;a.ProductID=0x0296;caps.FeatureReportByteLength=91;
    level=254;power=1;otherPeripheral(L"test",a,caps,r);assert(r[2].percent==99 && r[2].charging);
    r={};a.ProductID=0x00a6;level=255;power=0;otherPeripheral(L"test",a,caps,r);assert(r[0].percent==100 && !r[0].charging);
    Reading headset;BYTE corsair[]={0x64,0,0x88,0xb1,5};
    assert(headsetData(true,corsair,5,headset) && headset.percent==8 && headset.charging);
    corsair[4]=0;assert(!headsetData(true,corsair,5,headset));
    BYTE hyperx[]={0x51,2,98,0,0,0,0x80};
    assert(headsetData(false,hyperx,7,headset) && headset.percent==98 && headset.charging);
    assert(!headsetData(false,hyperx,6,headset));hyperx[2]=255;assert(!headsetData(false,hyperx,7,headset));
    for (auto type : {0,3}) {r={};kind=type;level=82;power=2;unrelated=true;
        LogitechDevice{nullptr,1}.read(r);auto& v=r[type==3 ? 0 : 2];
        assert(v.percent==82 && v.charging && v.name==L"Test");
    }
    r={};unifiedFlags=0;level=0;LogitechDevice{nullptr,1}.read(r);assert(r[0].percent==-1);
    groupedReceiver=true; unifiedFlags=2;
    a.VendorID=0x046d; a.ProductID=0xc548; caps={}; caps.UsagePage=0xff00;caps.Usage=2;
    caps.InputReportByteLength=20;caps.OutputReportByteLength=20;
    DeviceList inventory;
    otherPeripherals(L"test",a,caps,L"receiver-one",inventory);
    assert(inventory.size()==3);
    assert(inventory[0].kind==0 && inventory[0].id==L"receiver-one/slot/1" && inventory[0].reading.percent==25);
    assert(inventory[1].kind==2 && inventory[1].id==L"receiver-one/slot/2" && inventory[1].reading.percent==50);
    assert(inventory[2].kind==0 && inventory[2].id==L"receiver-one/unit/18AB7341" && inventory[2].reading.percent==75);
    assert(inventory[0].reading.name==inventory[2].reading.name);
    otherPeripherals(L"test",a,caps,L"receiver-two",inventory);
    assert(inventory.size()==6 && inventory[3].id==L"receiver-two/slot/1");
    unitSuffix=0x42;
    otherPeripherals(L"test",a,caps,L"receiver-one",inventory);
    assert(inventory[8].id==L"receiver-one/unit/18AB7342");
    groupedReceiver=false;
    mockPackets=true;
    auto sample=[&](USHORT vid,USHORT pid,USHORT page,USHORT usage,USHORT length,std::vector<BYTE> bytes) {
        a.VendorID=vid;a.ProductID=pid;caps={};caps.UsagePage=page;caps.Usage=usage;
        caps.InputReportByteLength=caps.OutputReportByteLength=caps.FeatureReportByteLength=length;
        r={};sent.clear();packet=std::move(bytes);
        otherPeripheral(L"test&mi_00&col02",a,caps,r);
    };
    std::vector<BYTE> compx={8,4,0,0,0,2,80,0,0x0f,0xad,0,0,0,0,0,0,0x3b};
    for (const auto& m:compxMice) {
        sample(m.vid,m.pid,0xff02,2,17,compx);
        assert(r[0].name==m.name && r[0].percent==80 && !r[0].charging && sent[16]==0x49);
    }
    compx[16]++;
    sample(0x3554,0xf505,0xff02,2,17,compx); assert(r[0].percent<0);
    sample(0x3554,0xffff,0xff02,2,17,compx); assert(sent.empty());
    level=8;power=1;sample(0x5253,0x1020,0xff01,1,65,{});
    assert(r[0].name==L"MCHOSE M7 Ultra" && r[0].percent==8 && r[0].charging);
    sample(0x1d57,0xfa60,10,0,8,{3,0x10,0x40,3,7});assert(sent.empty() && r[0].percent==70 && r[0].charging);
    sample(0x1d57,0xfa60,10,0,8,{3,0x10,0x50,3,7});assert(r[0].percent<0);
    productName=L"VGN S99 2.4G Dongle";echoSequence=true;
    sample(0x320f,0x5088,0xff1c,0x92,32,{4,0,0,0x1a,0,0,0,0,62,1});
    assert(sent[4]==6 && r[2].name==L"VGN S99" && r[2].percent==62 && r[2].charging);
    productName=L"Unknown";sample(0x320f,0x5088,0xff1c,0x92,32,{});assert(sent.empty());
    echoSequence=false;
    sample(0x1a2c,0xa036,0xff02,2,65,{0,0xaa,0x55,0xcc,0x33,0x0e,9,1});
    assert(r[2].name==L"AJAZZ AK820 Max Plus" && r[2].percent==9 && !r[2].charging);
    sample(0x1a2c,0xa034,0xff02,2,65,{0,0xaa,0x55,0xcc,0x33,0x0e,0,0});assert(r[2].percent<0);
    sample(0x3837,0x6045,0xff90,1,64,{0x55,0x65,100,4});
    assert(r[1].percent==100 && !r[1].charging && sent[1]==0x65);
    sample(0x3837,0x6045,0xff90,1,64,{0x55,0x65,0,26});assert(r[1].percent<0);
    sample(0x3837,0x6008,0xff00,1,64,{0x55,0xaa,1,0,3,0,1,0x0b,1,0x89,0});
    assert(r[1].percent==9 && r[1].charging);
    sample(0x3837,0x6008,0xff00,1,64,{0x55,0xaa,1,0,3,0,1,0x0b,1,0xe5,0});assert(r[1].percent<0);
    a.VersionNumber=5;level=9;featureWrites=0;
    sample(0x373b,0x107c,0xff22,1,64,{});
    assert(r[1].percent==9 && !r[1].charging && featureWrites==3);
    badLayout=true;featureWrites=0;sample(0x373b,0x107c,0xff22,1,64,{});assert(r[1].percent<0 && featureWrites==2);
    a.VersionNumber=6;featureWrites=0;sample(0x373b,0x107c,0xff22,1,64,{});assert(r[1].percent<0 && !featureWrites);
    puts("Mouse, keyboard and headset report checks passed.");
}
