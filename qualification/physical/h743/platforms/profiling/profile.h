/* SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C"
{
#endif
    void h743_profile_clock_init(void);
    uint32_t h743_profile_clock(void);
    void h743_profile_start(void);
    void h743_profile_stop(void);
    void h743_profile_report(void);
    void h743_profile_wait_enter(void);
    void h743_profile_wait_exit(void);
#ifdef __cplusplus
}
#endif
