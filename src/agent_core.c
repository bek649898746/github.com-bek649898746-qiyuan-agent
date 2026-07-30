/*
 * agent_core.c — Agent lifecycle
 * init → register → run → cleanup
 */
#include "qiyuan_agent.h"

static int g_initialized = 0;

int agent_init(AgentState *s) {
    if (g_initialized) return 0;
    memset(s, 0, sizeof(AgentState));

    if (config_load(&s->cfg) != 0) {
        fprintf(stderr, "[WARN] API key not set\n");
    }

    if (http_init(s) != 0) {
        fprintf(stderr, "[ERR] HTTP init failed\n");
        return -1;
    }

    s->running = 1;
    g_initialized = 1;
    return 0;
}

int agent_cleanup(AgentState *s) {
    if (!g_initialized) return 0;
    http_cleanup(s);
    watcher_cleanup();
    server_stop();
    g_initialized = 0;
    return 0;
}

int agent_register_tools(void) {
    tool_register("chat",    "DeepSeek chat: ask questions, get answers", "who are you");
    tool_register("scan",    "Scan all EXE engines and report health", "");
    tool_register("test",    "Test a specific engine: test <name>", "crypto");
    tool_register("call",    "Call an engine: call <name> <args>", "fft 8-point DFT");
    tool_register("write",   "Write file directly: write filename\\ncontent", "hello.c\\nint main(){return 0;}");
    tool_register("cmd",     "Execute shell command", "gcc -o hello hello.c");
    tool_register("route",   "Smart routing: auto-select best engine", "encrypt AES");
    return 7;
}
