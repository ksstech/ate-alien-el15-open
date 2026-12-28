#ifndef EL15_FS_MATH_H
#define EL15_FS_MATH_H
#define NAN      __builtin_nanf("")
#define INFINITY __builtin_inff()
#define isfinite(x) __builtin_isfinite(x)
#define isnan(x)    __builtin_isnan(x)
static inline float fabsf(float x)  { return __builtin_fabsf(x); }
static inline long  lroundf(float x) { return (x >= 0.0f) ? (long)(x + 0.5f) : (long)(x - 0.5f); }
#endif
