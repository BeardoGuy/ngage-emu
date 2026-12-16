/* ngage-emu: logging. The core reports through a host-supplied sink. */
#ifndef NG_LOG_H
#define NG_LOG_H

typedef enum {
    NG_LOG_ERROR = 0,
    NG_LOG_WARN  = 1,   /* guest did something UNPREDICTABLE or unmodelled */
    NG_LOG_INFO  = 2,
    NG_LOG_TRACE = 3
} NgLogLevel;

typedef void (*NgLogSink)(NgLogLevel level, const char *msg);

void ng_log_set_sink(NgLogSink sink);
void ng_log_set_level(NgLogLevel level);
int  ng_log_enabled(NgLogLevel level);
void ng_log(NgLogLevel level, const char *fmt, ...);

#endif
