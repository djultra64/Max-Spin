/* Bounded shader source builder. djultra64 */
#ifndef MAXSPIN_PC_SHADER_TEXT_H
#define MAXSPIN_PC_SHADER_TEXT_H
#include <stdarg.h>
#include <stdio.h>

typedef struct {
    char *data;
    int capacity, size;
} PcShaderText;

static void pc_shader_line(PcShaderText *s, const char *fmt, ...)
{
    if (s->size < 0) return;
    int space = s->capacity - s->size;
    if (space <= 0 || !s->data) { s->size = -1; return; }
    va_list args;
    va_start(args,fmt);
    int n = vsnprintf(s->data + s->size,space,fmt,args);
    va_end(args);
    s->size = n < 0 || n >= space ? -1 : s->size + n;
}
#endif
