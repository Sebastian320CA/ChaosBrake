/**
 * timing.h
 *
 * Time measurement with ClockCycles() and conversion to microseconds.
 */
#ifndef CHAOSBRAKE_TIMING_H
#define CHAOSBRAKE_TIMING_H

#include <stdint.h>

/* Reads the CPU cycle counter. Only differences between two reads are meaningful. */
uint64_t cb_cycles_now(void);

/* Frequency of the cycle counter on this system, in cycles per second. */
uint64_t cb_cycles_per_sec(void);

/* Converts a DIFFERENCE of cycles to microseconds. */
uint64_t cb_cycles_to_us(uint64_t cycles);

#endif /* CHAOSBRAKE_TIMING_H */
