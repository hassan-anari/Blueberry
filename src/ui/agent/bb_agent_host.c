/* Agent host binding registry (see bb_agent_host.h). Main thread only. */
#include "bb_agent_host.h"
#include <stddef.h>

static const bb_agent_host *g_host;
static uint64_t g_gen;

void bb_agent_host_publish(const bb_agent_host *h) { g_host = h; g_gen++; }
const bb_agent_host *bb_agent_host_get(void) { return g_host; }
uint64_t bb_agent_host_generation(void) { return g_gen; }
