/**
 * timing.c
 *
 * ClockCycles() reads the CPU cycle counter. Its frequency comes from the
 * QNX system page, filled in by the startup code at boot.
 */
#include "timing.h"

#include <sys/neutrino.h>   /* ClockCycles() */
#include <sys/syspage.h>    /* SYSPAGE_ENTRY() */

static uint64_t g_cycles_per_sec = 0;

uint64_t cb_cycles_now(void)
{
    return ClockCycles();
}

uint64_t cb_cycles_per_sec(void)
{
    if (g_cycles_per_sec == 0) {
        g_cycles_per_sec = SYSPAGE_ENTRY(qtime)->cycles_per_sec;
    }
    return g_cycles_per_sec;
}

uint64_t cb_cycles_to_us(uint64_t cycles)
{
    uint64_t cps = cb_cycles_per_sec();

    /* Splitting whole seconds and remainder avoids 64-bit overflow
     * of cycles * 1000000 for large cycle counts. */
    return (cycles / cps) * 1000000ULL
         + ((cycles % cps) * 1000000ULL) / cps;
}
