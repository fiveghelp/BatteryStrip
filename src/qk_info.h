#pragma once
#include <windows.h>
#include <string>

inline int usbInfoPercent(const std::string &text) {
    // INF_OUT emits e.g. <level>u<sleep><flag><os>-v<firmware in hex>.
    const size_t mode=text.find('u');
    if(mode<1 || mode>3 || (mode>1 && text[0]=='0'))return -1;
    int percent=0;
    for(size_t i=0;i<mode;i++){
        if(text[i]<'0' || text[i]>'9')return -1;
        percent=10*percent+text[i]-'0';
    }
    auto tail=text.substr(mode+1);
    if(tail.size()<8 || tail.size()>15)return -1;
    auto sleep=tail.substr(0,3);
    if(sleep!="s0m" && sleep!="s5m" && sleep!="s1q" && sleep!="s2q" &&
       sleep!="s1h" && sleep!="s3h" && sleep!="s6h")return -1;
    if((tail[3]!='y' && tail[3]!='n') || (tail[4]!='m' && tail[4]!='w') || tail.substr(5,2)!="-v")return -1;
    for(size_t i=7;i<tail.size();i++)
        if(!((tail[i]>='0' && tail[i]<='9') || (tail[i]>='a' && tail[i]<='f')))return -1;
    return percent>=1 && percent<=100 ? percent : -1;
}
void openKeyboardReader(HWND owner);
constexpr UINT keyboardReport=WM_APP+4;
