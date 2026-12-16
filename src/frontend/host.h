/* ngage-emu: SDL3 host (window, input, real-time pacing). */
#ifndef NG_HOST_H
#define NG_HOST_H

#include "machine.h"

typedef struct NgHostOptions
{
    int headless;                  /* no window: run flat out for max_cycles */
    unsigned long long max_cycles; /* 0 = unlimited */
    int scale;
    int fullscreen; /* start fullscreen (F11 toggles) */
} NgHostOptions;

/* Returns the process exit code. */
int ng_host_run(NgMachine *m, const NgHostOptions *opt);

#endif
