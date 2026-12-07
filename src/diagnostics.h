#ifndef SVEN_VR_DIAGNOSTICS_H
#define SVEN_VR_DIAGNOSTICS_H
#include <stdarg.h>
#include <stdio.h>

static inline void vr_log(const char *format, ...)
{
#ifdef _WIN32
    /* Sven is a GUI application and usually has no console stream. */
    FILE *log = fopen("svenvr.log", "a");
    FILE *out = log ? log : stderr;
#else
    FILE *out = stderr;
#endif
    va_list args;
    va_start(args, format);
    vfprintf(out, format, args);
    va_end(args);
#ifdef _WIN32
    if (log) fclose(log);
#endif
}
#endif
