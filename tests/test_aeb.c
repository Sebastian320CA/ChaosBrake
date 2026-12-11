/**
 * test_aeb.c
 *
 * Host unit test for the AEB decision logic (no QNX needed).
 * Build: gcc -std=gnu11 -Wall -Wextra -Icommon/include -Iaeb \
 *            tests/test_aeb.c aeb/aeb_logic.c -o /tmp/test_aeb
 */
#include <assert.h>
#include <stdio.h>

#include "aeb_logic.h"

int main(void)
{
    /* 50 km/h = 13889 mm/s */
    cb_aeb_decision_t d;

    d = cb_aeb_decide(13889, 50000, 1);   /* 50 m -> TTC ~3.6 s */
    printf("50 m : state=%d ttc=%u us\n", d.state, d.ttc_us);
    assert(d.state == CB_AEB_CLEAR);

    d = cb_aeb_decide(13889, 30000, 1);   /* 30 m -> TTC ~2.16 s */
    printf("30 m : state=%d ttc=%u us\n", d.state, d.ttc_us);
    assert(d.state == CB_AEB_WARN);

    d = cb_aeb_decide(13889, 15000, 1);   /* 15 m -> TTC ~1.08 s */
    printf("15 m : state=%d ttc=%u us\n", d.state, d.ttc_us);
    assert(d.state == CB_AEB_BRAKE);

    d = cb_aeb_decide(13889, 15000, 0);   /* sensor fault */
    assert(d.state == CB_AEB_FAULT);

    d = cb_aeb_decide(0, 15000, 1);       /* stopped */
    assert(d.state == CB_AEB_CLEAR);

    d = cb_aeb_decide(13889, 0, 1);       /* already in contact */
    assert(d.state == CB_AEB_BRAKE && d.ttc_us == 0);

    puts("OK");
    return 0;
}
