/*
 * Aether-x86 OS - Hardware x87 FPU Math Library Implementation (Phase 3 Rewrite)
 */
#include "libm_fpu.h"

double aether_fabs(double x) {
    double r;
    __asm__ volatile ("fabs" : "=t"(r) : "0"(x));
    return r;
}

double aether_sqrt(double x) {
    if (x <= 0.0) return 0.0;
    double r;
    __asm__ volatile ("fsqrt" : "=t"(r) : "0"(x));
    return r;
}

double aether_sin(double x) {
    double r;
    __asm__ volatile ("fsin" : "=t"(r) : "0"(x));
    return r;
}

double aether_cos(double x) {
    double r;
    __asm__ volatile ("fcos" : "=t"(r) : "0"(x));
    return r;
}

double aether_tan(double x) {
    double c = aether_cos(x);
    if (aether_fabs(c) < 1e-12) return 0.0;
    return aether_sin(x) / c;
}

double aether_atan2(double y, double x) {
    double r;
    __asm__ volatile ("fpatan" : "=t"(r) : "0"(x), "u"(y) : "st(1)");
    return r;
}

double aether_atan(double x) {
    return aether_atan2(x, 1.0);
}

double aether_asin(double x) {
    if (x >= 1.0) return AETHER_HALF_PI;
    if (x <= -1.0) return -AETHER_HALF_PI;
    return aether_atan2(x, aether_sqrt(1.0 - x * x));
}

double aether_acos(double x) {
    if (x >= 1.0) return 0.0;
    if (x <= -1.0) return AETHER_PI;
    return aether_atan2(aether_sqrt(1.0 - x * x), x);
}

double aether_hypot(double x, double y) {
    return aether_sqrt(x * x + y * y);
}

double aether_floor(double x) {
    int32_t i = (int32_t)x;
    double d = (double)i;
    return (d > x) ? (d - 1.0) : d;
}

double aether_ceil(double x) {
    int32_t i = (int32_t)x;
    double d = (double)i;
    return (d < x) ? (d + 1.0) : d;
}

double aether_fmod(double x, double y) {
    if (y == 0.0) return 0.0;
    int32_t q = (int32_t)(x / y);
    return x - (double)q * y;
}
