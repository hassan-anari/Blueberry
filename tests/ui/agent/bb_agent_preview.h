/* Shared set-up for the Agent UI tests and the owner-review preview (test code only, owner: L-AGENT-UI): installs a
 * LABELLED workspace adapter whose open workspace / brand are the fixture scope, and binds the fixture transport to
 * the shell's Agent model. Never compiled into blueberry.exe. */
#ifndef BB_AGENT_PREVIEW_H
#define BB_AGENT_PREVIEW_H
#include "bb_shell_priv.h"
#include "bb_workspace.h"
#include "bb_agent.h"
#include "bb_agent_fixture.h"
#include <string.h>
#include <stdio.h>

static bb_ws_service g_agent_ws;

static inline void agent_preview_scope(const char *ws, const char *brand) {
    memset(&g_agent_ws, 0, sizeof g_agent_ws);
    g_agent_ws.fixture = FX_LABEL;
    snprintf(g_agent_ws.open_ws, sizeof g_agent_ws.open_ws, "%s", ws ? ws : "");
    snprintf(g_agent_ws.open_brand, sizeof g_agent_ws.open_brand, "%s", brand ? brand : "");
    bb_services_set_ws(&g_agent_ws, NULL);
}

static inline void agent_preview_bind(bb_shell *sh, fx_server *s) {
    bb_agent_transport t = fx_transport(s);
    agent_preview_scope(FX_WS, FX_BRAND);
    bb_shell_agent_set_transport(sh, &t);
}
#endif
