#include <assert.h>
#include <stdio.h>
#include "app_slideshow.h"
int main(void) {
    app_slideshow_t s = {0};
    assert(!app_slideshow_due(&s, 10000000));
    assert(!app_slideshow_pause(&s, 10000000));
    app_slideshow_start(&s, 3, 0);
    assert(!app_slideshow_due(&s, 2999999));
    assert(app_slideshow_due(&s, 3000000));
    assert(app_slideshow_pause(&s, 2000000));
    assert(s.paused && !app_slideshow_due(&s, 900000000));
    assert(app_slideshow_pause(&s, 900000000));
    assert(!s.paused && !app_slideshow_due(&s, 902999999));
    assert(app_slideshow_due(&s, 903000000));
    app_slideshow_start(&s, 60, 0);
    for (int i = 0; i < 10000; i++) {
        int64_t now = s.next_us;
        assert(app_slideshow_due(&s, now));
        s.next_us = now + (int64_t)s.seconds * 1000000;
        assert(!app_slideshow_due(&s, now));
    }
    app_slideshow_start(&s, 999999, 0);
    assert(s.seconds == 86400 && s.next_us == INT64_C(86400000000));
    puts("Slideshow timing, pause/resume and repeated advance passed.");
}
