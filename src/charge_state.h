#pragma once

enum class ChargeAlert { none, low, full };
struct ChargeState {
    unsigned flags;
    ChargeAlert alert;
};
inline ChargeState chargeTransition(unsigned flags,int percent,int lowThreshold=10){
    constexpr unsigned lowSent=1, seenBelowFull=2;
    if(percent<0 || percent>100)return {flags,ChargeAlert::none};
    if(percent==100)return {0,(flags & seenBelowFull)?ChargeAlert::full:ChargeAlert::none};
    if(percent>=lowThreshold)return {seenBelowFull,ChargeAlert::none};
    return {lowSent|seenBelowFull,(flags & lowSent)?ChargeAlert::none:ChargeAlert::low};
}
