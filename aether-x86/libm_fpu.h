/*
 * Aether-x86 OS - Hardware x87 FPU Math Library (Phase 3 Rewrite)
 * Freestanding libm primitives powered by the real x87 FPU enabled in cpu.c.
 */
#ifndef AETHER_LIBM_FPU_H
#define AETHER_LIBM_FPU_H

#include "types.h"

#define AETHER_PI      3.14159265358979323846
#define AETHER_HALF_PI 1.57079632679489661923

double aether_fabs(double x);
double aether_sqrt(double x);
double aether_sin(double x);
double aether_cos(double x);
double aether_tan(double x);
double aether_atan2(double y, double x);
double aether_atan(double x);
double aether_asin(double x);
double aether_acos(double x);
double aether_hypot(double x, double y);
double aether_floor(double x);
double aether_ceil(double x);
double aether_fmod(double x, double y);

#endif
