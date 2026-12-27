// Code for bench.py. See example.c for how to build it.

#define EXPORT(name) __attribute__((export_name(#name)))
typedef unsigned int u32;

EXPORT(nop) int nop(int x) { return x; }

EXPORT(fib) int fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }

static unsigned char mem[2000];

EXPORT(sieve) int sieve(int n)
{
    int count = 0;
    for(int i = 0; i < n; i++) mem[i] = 1;
    for(int i = 2; i < n; i++) {
        if(!mem[i]) continue;
        count++;
        for(int j = i * 2; j < n; j += i) mem[j] = 0;
    }
    return count;
}

EXPORT(crc) int crc(int n)
{
    u32 c = 0xffffffff;
    for(int i = 0; i < n; i++) {
        c ^= i & 0xff;
        for(int k = 0; k < 8; k++)
            c = c & 1 ? (c >> 1) ^ 0xedb88320 : c >> 1;
    }
    return ~c;
}

EXPORT(mandel) int mandel(int n)
{
    int total = 0;
    for(int j = 0; j < n; j++)
    for(int i = 0; i < n; i++) {
        int a = i * 12288 / n - 8192, b = j * 8192 / n - 4096;
        int x = 0, y = 0, k = 0;
        while(k < 30) {
            int x2 = (x * x) >> 12, y2 = (y * y) >> 12;
            if(x2 + y2 > 16384) break;
            y = ((x * y) >> 11) + b;
            x = x2 - y2 + a;
            k++;
        }
        total += k;
    }
    return total;
}

// The calculator has no FPU, so both sides emulate doubles in software
EXPORT(floats) double floats(int n)
{
    double x = 0.5;
    for(int i = 0; i < n; i++) x = 3.7 * x * (1.0 - x);
    return x;
}
