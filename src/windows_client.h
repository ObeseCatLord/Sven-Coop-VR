#pragma once
#include <stdbool.h>
#include <stdint.h>

/* All client callbacks rely on the 5.26 layout, including those resolved
   before V_CalcRefdef. */
static inline bool vr_windows_client_supported(uint32_t stamp, uint32_t image_size,
    uintptr_t base, uintptr_t refdef)
{
    return stamp == 0x6752088d && image_size == 0x66b000 && refdef > base &&
        refdef - base == 0x72390;
}
