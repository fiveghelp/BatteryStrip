#include "charge_state.h"
#include <cassert>
int main(){
    using E=ChargeAlert;
    unsigned flag=0;
    auto read=[&](int pct,E want){
        auto next=chargeTransition(flag,pct);
        assert(next.alert==want); flag=next.flags;
    };
    read(100,E::none);read(10,E::none);read(9,E::low);read(5,E::none);
    read(-1,E::none);read(0,E::none);read(10,E::none);read(3,E::low);
    read(99,E::none);read(100,E::full);read(-1,E::none);read(100,E::none);
    read(99,E::none);read(100,E::full);
    unsigned mouse=0,headset=0;
    auto custom=[&](unsigned& last,int percent,int limit,E expected) {
        auto next=chargeTransition(last,percent,limit);
        assert(next.alert==expected);
        last=next.flags;
    };
    custom(mouse,6,5,E::none);
    custom(headset,20,20,E::none);custom(headset,19,20,E::low);
    custom(mouse,5,5,E::none);custom(mouse,4,5,E::low);
    custom(headset,18,20,E::none);custom(headset,18,15,E::none);custom(headset,14,15,E::low);
    custom(mouse,100,5,E::full);custom(mouse,100,5,E::none);
    custom(mouse,100,100,E::none);custom(mouse,99,100,E::low);
    custom(mouse,1,1,E::none);custom(mouse,0,1,E::low);custom(mouse,-1,1,E::none);
}
