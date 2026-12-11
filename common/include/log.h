/**
 * log.h
 *
 * Minimal logging: level, process name and monotonic timestamp, written to stderr.
 * Never call it on a real-time critical path: it performs I/O.
 */
#ifndef CHAOSBRAKE_LOG_H
#define CHAOSBRAKE_LOG_H

typedef enum {
    CB_LOG_DEBUG = 0,
    CB_LOG_INFO  = 1,
    CB_LOG_WARN  = 2,
    CB_LOG_ERROR = 3
} cb_log_level_t;

/* Call once at process start. proc_name appears on every line;
 * messages below min_level are discarded. */
void cb_log_init(const char *proc_name, cb_log_level_t min_level);

/* Writes one log line (printf-style). */
void cb_log(cb_log_level_t level, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));

#define CB_LOGD(...) cb_log(CB_LOG_DEBUG, __VA_ARGS__)
#define CB_LOGI(...) cb_log(CB_LOG_INFO,  __VA_ARGS__)
#define CB_LOGW(...) cb_log(CB_LOG_WARN,  __VA_ARGS__)
#define CB_LOGE(...) cb_log(CB_LOG_ERROR, __VA_ARGS__)

#endif /* CHAOSBRAKE_LOG_H */
