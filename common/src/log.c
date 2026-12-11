/**
 * log.c
 *
 * Each line is formatted into a local buffer and written with a single write()
 * call, so lines from different processes do not interleave.
 */
#include "log.h"

#include <stdarg.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

static const char    *g_name = "cb";
static cb_log_level_t g_min  = CB_LOG_INFO;

static const char *level_str(cb_log_level_t level)
{
    switch (level) {
    case CB_LOG_DEBUG: return "DEBUG";
    case CB_LOG_INFO:  return "INFO ";
    case CB_LOG_WARN:  return "WARN ";
    case CB_LOG_ERROR: return "ERROR";
    default:           return "?????";
    }
}

void cb_log_init(const char *proc_name, cb_log_level_t min_level)
{
    if (proc_name != NULL) {
        g_name = proc_name;
    }
    g_min = min_level;
}

void cb_log(cb_log_level_t level, const char *fmt, ...)
{
    if (level < g_min) {
        return;
    }

    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);

    char line[256];
    int n = snprintf(line, sizeof line, "[%5lld.%06ld] [%s] %s ",
                     (long long)ts.tv_sec, ts.tv_nsec / 1000,
                     g_name, level_str(level));
    if (n < 0) {
        return;
    }
    if (n > (int)sizeof line - 2) {
        n = (int)sizeof line - 2;
    }

    size_t room = sizeof line - (size_t)n - 1;   /* keep 1 byte for '\n' */

    va_list ap;
    va_start(ap, fmt);
    int m = vsnprintf(line + n, room, fmt, ap);
    va_end(ap);

    size_t len = (size_t)n;
    if (m > 0) {
        len += ((size_t)m < room) ? (size_t)m : room - 1;
    }
    line[len++] = '\n';

    ssize_t r = write(STDERR_FILENO, line, len);
    (void)r;
}
