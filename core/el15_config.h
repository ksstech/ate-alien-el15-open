// SPDX-License-Identifier: AGPL-3.0-or-later
// el15_config.h — Build configuration with optional private credentials.h override
#ifndef EL15_CONFIG_H
#define EL15_CONFIG_H

#if defined(__has_include)
  #if __has_include("credentials.h")
    #include "credentials.h"
  #endif
#endif

#ifndef el15PRIV_OWNER_NAME
  #define el15PRIV_OWNER_NAME   "EL15-OPEN"
#endif

#ifndef el15PRIV_BLE_NAME
  #define el15PRIV_BLE_NAME     "EL15"
#endif

#ifndef el15PRIV_BLE_ACL_MAC0
  #define el15PRIV_BLE_ACL_MAC0 ""
#endif

#define EL15_FW_VERSION "0.1.12"

// Optional compile-gated compatibility with Alientek atk-xtool binary BT protocol (0xAF/0xDF)
#ifndef EL15_ENABLE_ATK_PROTO
  #define EL15_ENABLE_ATK_PROTO 1
#endif

#endif // EL15_CONFIG_H
