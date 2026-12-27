/* The few libc functions that wasm3 needs. Native modules can't access the
   add-in's libc, apart from what's in mp_fun_table. */
#include "py/dynruntime.h"

void *memcpy(void *dest, void const *src, size_t n)
{
    return mp_fun_table.memmove_(dest, src, n);
}
void *memmove(void *dest, void const *src, size_t n)
{
    return mp_fun_table.memmove_(dest, src, n);
}
void *memset(void *s, int c, size_t n)
{
    return mp_fun_table.memset_(s, c, n);
}
int memcmp(void const *a_, void const *b_, size_t n)
{
    unsigned char const *a = a_, *b = b_;
    for(size_t i = 0; i < n; i++)
        if(a[i] != b[i])
            return a[i] - b[i];
    return 0;
}
size_t strlen(char const *s)
{
    size_t n = 0;
    while(s[n])
        n++;
    return n;
}
int strcmp(char const *a, char const *b)
{
    while(*a && *a == *b)
        a++, b++;
    return (unsigned char)*a - (unsigned char)*b;
}

/* Not reached in practice, wasm3 only uses it for internal errors. */
void abort(void)
{
    mp_raise_msg(&mp_type_RuntimeError, MP_ERROR_TEXT("wasm: aborted"));
}

/* These are used by parts of wasm3 that we don't call (running from a command
   line and accessing files). The linker needs them, as it can't discard unused
   functions. */
#define UNUSED(name) int name(void) { return 0; }
int errno;
UNUSED(fopen) UNUSED(fclose) UNUSED(fread) UNUSED(fseek) UNUSED(ftell)
UNUSED(remove) UNUSED(rename)
UNUSED(strtod) UNUSED(strtoll) UNUSED(strtoull)
