// Code for test.py. See example.c for how to build it.

#include <stdint.h>
#define EXPORT(name) __attribute__((export_name(#name)))
#define IMPORT(name) __attribute__((import_module("env"), import_name(#name)))

IMPORT(add) int py_add(int a, int b);
IMPORT(log) void py_log(int64_t a, double b, float c);
IMPORT(recurse) int py_recurse(int n);

// Arguments and return values
EXPORT(add) int add(int a, int b) { return a + b; }
EXPORT(add64) int64_t add64(int64_t a, int64_t b) { return a + b; }
EXPORT(square) float square(float x) { return x * x; }
EXPORT(mixed) double mixed(int a, int64_t b, float c, double d)
{
    return a + b + c + d;
}

// Calls
EXPORT(fib) int fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
EXPORT(callback) int callback(int a)
{
    py_log(-5000000000LL, 1.5, 0.25f);
    return py_add(a, 1) * 2;
}
EXPORT(recurse) int recurse(int n)
{
    int x = n * 3;
    return py_recurse(n) + x;
}
static int inc(int x) { return x + 1; }
static int twice(int x) { return x * 2; }
static int (*const volatile table[])(int) = { inc, twice };
EXPORT(indirect) int indirect(int i, int x) { return table[i](x); }

// Memory
static unsigned char buffer[4096];
EXPORT(get_buffer) unsigned char *get_buffer(void) { return buffer; }

struct __attribute__((packed)) unaligned {
    char a;
    int b;
    short c;
    int64_t d;
};
EXPORT(fill) void fill(void)
{
    struct unaligned *p = (void *)buffer;
    p->a = 1;
    p->b = 0x11223344;
    p->c = 0x5566;
    p->d = 0x0102030405060708LL;
}
EXPORT(crc) uint32_t crc(int n)
{
    uint32_t c = 0xffffffff;
    for(int i = 0; i < n; i++) {
        c ^= buffer[i];
        for(int k = 0; k < 8; k++)
            c = (c >> 1) ^ (0xedb88320 & -(c & 1));
    }
    return ~c;
}
EXPORT(sieve) int sieve(int n)
{
    static unsigned char prime[20000];
    int count = 0;
    for(int i = 0; i < n; i++) prime[i] = 1;
    for(int i = 2; i < n; i++) {
        if(!prime[i]) continue;
        count++;
        for(int j = i * 2; j < n; j += i) prime[j] = 0;
    }
    return count;
}
EXPORT(grow) int grow(int pages) { return __builtin_wasm_memory_grow(0, pages); }

// Errors
EXPORT(divide) int divide(int a, int b) { return a / b; }
EXPORT(bad_address) int bad_address(void)
{
    return *(volatile int *)0x7fffff00;
}
EXPORT(overflow) int overflow(int n)
{
    volatile int x = n;
    return overflow(n + 1) + x;
}
EXPORT(forever) void forever(void)
{
    volatile int x = 0;
    for(;;) x++;
}
