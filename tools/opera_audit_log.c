#include <stdarg.h>
#include <stdio.h>

void audit_log(int level, const char *format, ...)
{
    va_list args;
    (void)level;
    va_start(args, format);
    vfprintf(stderr, format, args);
    va_end(args);
}
