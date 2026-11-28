#include "qk_info.h"
#include <cassert>
int main(){
    assert(usbInfoPercent("36us5mny-v108")==-1);
    assert(usbInfoPercent("36us5mnw-v108")==36);
    assert(usbInfoPercent("100us0mym-v111")==100);
    assert(usbInfoPercent("1us1qnw-v10a")==1);
    for(auto s:{"100","0us5mnw-v108","112us5mnw-v108","87b3s0mnw-v108","97us5mnw-v","36us5mnw-v11!","-vus5mnw-v108"})
        assert(usbInfoPercent(s)==-1);
}
