#pragma once
#include <stdint.h>
// Saturate to signed 16 bit. The Cortex-M0+ (RP2040) has no SSAT instruction.
static inline int32_t pm_sat16(int32_t v)
{
#if __ARM_ARCH_6M__
  if (v >  32767) return  32767;
  if (v < -32768) return -32768;
  return v;
#else
  int32_t r;
  __asm("ssat %0, #16, %1" : "=r"(r) : "r"(v));
  return r;
#endif
}
