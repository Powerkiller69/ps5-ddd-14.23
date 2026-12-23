#ifndef DDD_TARGET_H
#define DDD_TARGET_H
#include <stdint.h>

#define DDD_EXPECTED_FW       0x13600000u      /* 13.60 */
#define DDD_FUNCTION_NAME     "turnOffBdDrive"
#define DDD_FUNCTION_RVA      UINT64_C(0x3BC190)
#define DDD_DEBUG_HOST        "192.168.2.55"
#define DDD_DEBUG_PORT        744

#define DDD_PATCH_ENABLED     1
#define DDD_PATCH_VALUE       0x90C3C031u

#endif