/* Equality for hot texture and palette reuse paths. Own work: djultra64. */
#ifndef MAXSPIN_PC_TEXTURE_BYTES_H
#define MAXSPIN_PC_TEXTURE_BYTES_H

#include <stdint.h>
#include <string.h>

/* The Windows CRT benefits from explicit vector loads. On Linux glibc already
 * dispatches memcmp for the current CPU, including short and unaligned mips. */
#if defined(_WIN32) && defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))
#include <immintrin.h>
/* Keep AVX2 local to the dispatched routine. In particular, the executable
 * and the portable fallback must run on machines without that ISA. */
__attribute__((target("avx2"),noinline))
static int pc_texture_equal_avx2(const uint8_t *a,const uint8_t *b,size_t n)
{
    while(n>=128) {
        __m256i d0=_mm256_xor_si256(_mm256_loadu_si256((const void *)a),
                                    _mm256_loadu_si256((const void *)b));
        __m256i d1=_mm256_xor_si256(_mm256_loadu_si256((const void *)(a+32)),
                                    _mm256_loadu_si256((const void *)(b+32)));
        __m256i d2=_mm256_xor_si256(_mm256_loadu_si256((const void *)(a+64)),
                                    _mm256_loadu_si256((const void *)(b+64)));
        __m256i d3=_mm256_xor_si256(_mm256_loadu_si256((const void *)(a+96)),
                                    _mm256_loadu_si256((const void *)(b+96)));
        __m256i d=_mm256_or_si256(_mm256_or_si256(d0,d1),_mm256_or_si256(d2,d3));
        if(!_mm256_testz_si256(d,d)) return 0;
        a+=128;
        b+=128;
        n-=128;
    }
    return !n || !memcmp(a,b,n);
}
#endif

static inline int pc_texture_equal(const void *a,const void *b,size_t n)
{
#if defined(_WIN32) && defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))
    if(n>=128 && __builtin_cpu_supports("avx2"))
        return pc_texture_equal_avx2(a,b,n);
#endif
    return !n || !memcmp(a,b,n);
}
#endif
