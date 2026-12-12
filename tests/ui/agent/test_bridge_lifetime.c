/* PH04-AB-M1-R01 (QA-M1-F02): controller / model lifetime regression (teardown in every order, controller recreation,
 * model switch). Shares test_bridge_ctl.c's scripted transport, environment and request builder; see test_teardown()
 * there. CI runs it repeatedly under freed-memory poisoning (Linux MALLOC_PERTURB_ + ASan, Windows page heap). */
#define BB_CTL_LIFETIME 1
#include "test_bridge_ctl.c"
