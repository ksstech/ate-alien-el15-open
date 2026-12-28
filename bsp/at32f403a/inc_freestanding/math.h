#ifndef EL15_FS_MATH_H
#define EL15_FS_MATH_H
#define NAN      __builtin_nanf("")
#define INFINITY __builtin_inff()
#define isfinite(x) __builtin_isfinite(x)
#define isnan(x)    __builtin_isnan(x)
static inline double fabs(double x) { return (x < 0.0) ? -x : x; }
static inline float  fabsf(float x) { return __builtin_fabsf(x); }
static inline long   lround_d(double x)  { return (x >= 0.0) ? (long)(x + 0.5) : (long)(x - 0.5); }
static inline double llround_d(double x) { return (x >= 0.0) ? (double)(long long)(x + 0.5) : (double)(long long)(x - 0.5); }
#define llround(x) ((long long)llround_d((double)(x)))
#define lround(x)  lround_d((double)(x))
#endif
