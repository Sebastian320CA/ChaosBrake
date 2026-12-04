/**
 * ClockCycles, conversación  a µs
 * 
 */
#ifndef CHAOSBRAKE_TIMING_H
#define CHAOSBRAKE_TIMING_H

#include <stdint.h>

uint64_t cb_cycles_now(void);

uint64_t cb_cycles_per_sec(void);

uint64_t cb_cycles_to_us(uint64_t cycles);


#endif //CHAOSBRAKE_TIMING_H