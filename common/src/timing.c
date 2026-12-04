#include "timing.h"

#include <sys/neutrino.h>
#include <sys/syspage.h>

static uint64_t cb_cycles_per_sec = 0;

uint64_t cb_cycles_now(void){
    return ClockCycles();
}

uint64_t cb_cycles_per_sec(void){
    if(cb_cycles_per_sec == 0){
        cb_cycles_per_sec = SYSPAGE_ENTRY(qtime) -> cycles_per_sec;
    }
    return cb_cycles_per_sec;
}

uint64_t cb_cycles_to_us(uint64_t cycles){
    uint64_t cps = cb_cycles_per_sec();

    return (cycles / cps) * 1000000 + (cycles % cps) * 1000000 / cps;
    
}