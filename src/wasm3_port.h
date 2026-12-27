/* Configuration of wasm3.

   This has to be included before any wasm3 header, with the same contents in
   every file, because it changes the layout of wasm3's structures. The Makefile
   does it with -include for wasm3's own files. */

#ifndef WASM3_PORT_H
#define WASM3_PORT_H

#include <stddef.h>
#include <stdlib.h>

/* Memory. These bound the C stack that compiling a function needs, as well as
   how complex a function can be. */
#define d_m3MaxFunctionStackHeight      512
#define d_m3ValCtrlDepth                64
#define d_m3MaxConstantTableSize        64
#define d_m3CodePageAlignSize           1024

/* How much C stack running WASM code can use before it traps with "stack
   overflow". Each nested WASM call takes around 70 bytes. The stack is 16 kB on
   the fx-CG 50; wasm3 uses less than this if d_m3HostStackBase() shows that
   there isn't enough left. */
#ifndef d_m3MaxNativeStack
#define d_m3MaxNativeStack              (8 * 1024)
#endif

/* Leave out what compilers don't emit by default, to save space. */
#define d_m3VerboseErrorMessages        0
#define d_m3HasMultiMemory              0
#define d_m3HasMemory64                 0
#define d_m3HasTypedRefs                0
#define d_m3HasStackSwitching           0
#define d_m3HasSnapshots                0
#define d_m3HasExceptionHandling        0
#define d_m3HasAtomics                  0
#define d_m3HasGasMetering              0
#define d_m3HasWideArithmetic           0
#define d_m3HasCompactImports           0
#define d_m3HasRefTypes                 0

/* There are no threads or thread-local storage. */
#define M3_THREAD_LOCAL
#define M3_HAS_THREAD_LOCAL             0

/* Interrupt loops when AC/ON is pressed. */
#define d_m3LoopYield                   pe_wasm_yield
#define m3_Yield                        pe_wasm_yield
extern int yield_countdown;
char const *m3_YieldSlow(void);
static inline char const *pe_wasm_yield(void)
{
    return __builtin_expect(--yield_countdown < 0, 0) ? m3_YieldSlow() : 0;
}

/* Lowest address of the C stack, or NULL if unknown. */
void *pe_wasm_stack_base(void);
#define d_m3HostStackBase               pe_wasm_stack_base

/* Native modules can't use stdio. */
#include <stdio.h>
#undef stderr
#define stderr NULL
#define fprintf(...) ((void)0)

/* wasm3's memory comes from the Python heap (see module.c). */
void *pe_wasm_calloc(size_t count, size_t size);
void *pe_wasm_realloc(void *ptr, size_t size);
void pe_wasm_free(void *ptr);

#ifdef WASM3_SOURCE
/* wasm3 uses memcpy() for every load and store, because WASM allows unaligned
   addresses. That would be a slow function call. Almost all accesses are
   aligned, so handle those inline. */
#include <string.h>
#include <stdint.h>
typedef uint32_t __attribute__((may_alias)) pe_wasm_u32;
typedef uint16_t __attribute__((may_alias)) pe_wasm_u16;
static inline __attribute__((always_inline)) void *pe_wasm_copy(void *d,
    void const *s, size_t n)
{
    uintptr_t a = (uintptr_t)d | (uintptr_t)s;
    if(n == 1) {
        *(uint8_t *)d = *(uint8_t const *)s;
        return d;
    }
    if(n == 2 && !(a & 1)) {
        *(pe_wasm_u16 *)d = *(pe_wasm_u16 const *)s;
        return d;
    }
    if(n == 4 && !(a & 3)) {
        *(pe_wasm_u32 *)d = *(pe_wasm_u32 const *)s;
        return d;
    }
    if(n == 8 && !(a & 3)) {
        pe_wasm_u32 *D = d, x = ((pe_wasm_u32 const *)s)[0];
        D[1] = ((pe_wasm_u32 const *)s)[1];
        D[0] = x;
        return d;
    }
    /* The builtin tells GCC that `d` doesn't escape even with -ffreestanding;
       otherwise it couldn't use tail calls after a load. */
    return __builtin_memcpy(d, s, n);
}
#define memcpy(d, s, n) \
    (__builtin_constant_p(n) ? pe_wasm_copy(d, s, n) : (memcpy)(d, s, n))

#define calloc  pe_wasm_calloc
#define realloc pe_wasm_realloc
#define free    pe_wasm_free
#endif

#endif /* WASM3_PORT_H */
