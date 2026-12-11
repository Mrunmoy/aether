#ifndef CROSS_SERVICE_H
#define CROSS_SERVICE_H
#include "telemetry_core.h"
#ifdef __cplusplus
extern "C"
{
#endif
    void cross_init(void);
    aether_lite_context* cross_runtime(void);
    unsigned cross_calls(void);
    unsigned cross_notifications(void);
#ifdef __cplusplus
}
#endif
#endif
