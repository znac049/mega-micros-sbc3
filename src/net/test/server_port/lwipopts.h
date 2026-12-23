/* The test server's lwIP options: as the client's, but a PPP server (as the
 * WT32-ETH01 router is), which needs lwIP's authentication code */
#include "../../port/lwipopts.h"
#undef PPP_SERVER
#define PPP_SERVER      1
#undef PAP_SUPPORT
#define PAP_SUPPORT     1
