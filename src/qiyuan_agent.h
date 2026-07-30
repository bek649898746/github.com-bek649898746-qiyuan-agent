/*
 * qiyuan_agent.h — 启元原生Agent壳 v1
 * WinHTTP + SSE 流式 + DeepSeek API
 * seed=828 | 2026-07-30 | 分阶段方案 Phase 1
 */
#ifndef QIYUAN_AGENT_H
#define QIYUAN_AGENT_H

#include <windows.h>
#include <winhttp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ─── 配置 ─── */
#define AGENT_VERSION       "7.0.0"
#define AGENT_NAME          "qiyuan-agent"
#define DEFAULT_API_URL     L"https://api.deepseek.com/v1/chat/completions"
#define DEFAULT_MODEL       "deepseek-chat"
#define MAX_BUF             65536
#define MAX_LINE            4096
#define REQUEST_TIMEOUT_MS  60000
#define MAX_HISTORY         128
#define MAX_TURNS           10

/* ─── Work root: agent auto-detects its home ─── */
extern char g_work_root[512];   /* 最大工具调用轮数 */

/* ─── 配置结构体 ─── */
typedef struct {
    wchar_t api_url[512];
    wchar_t api_key[256];
    wchar_t model[128];
    int    max_tokens;
    double temperature;
    int    use_local;       /* 1=本地推理 (http://), 0=远端 (https://) */
} AgentConfig;

/* ─── 对话消息 ─── */
typedef struct {
    char role[16];
    char content[4096];
} HistoryEntry;

/* ─── Agent 状态 ─── */
typedef struct {
    AgentConfig  cfg;
    HistoryEntry history[MAX_HISTORY];
    int          history_count;
    int          running;
    HINTERNET    hSession;
    int          api_calls;
} AgentState;

/* ─── 模式枚举 ─── */
typedef enum {
    MODE_REPL,
    MODE_ONESHOT,
    MODE_AGENT_STDIO,
    MODE_SERVER,
    MODE_DAEMON,
    MODE_TEST
} AgentMode;

/* ─── 公开接口 ─── */

/* config.c */
int  config_load(AgentConfig *cfg);
void config_set_defaults(AgentConfig *cfg);

/* http_client.c */
int  http_init(AgentState *s);
void http_cleanup(AgentState *s);
int  http_chat(AgentState *s, const char *user_msg, char *reply, int reply_sz);

/* json_extract.c */
int  json_extract_content(const char *json, char *out, int out_sz);
int  json_extract_sse(const char *sse_line, char *out, int out_sz);

/* main.c */
int  agent_repl(AgentState *s);
int  agent_oneshot(AgentState *s, const char *query);

/* tool_exec.c */
int  tool_execute(const char *engine, const char *args, char *result, int result_sz, int timeout_ms);
void tool_register(const char *name, const char *desc, const char *usage);
int  tool_build_system_prompt(char *buf, int buf_sz);
int  tool_parse_call(const char *text, char *name, int name_sz, char *args, int args_sz);

/* session.c */
int  session_save(AgentState *s);
int  session_load(AgentState *s);
int  session_compact(AgentState *s);

/* context_compact.c */
int  context_compact(AgentState *s);

/* learn.c */
int  learn_log_call(const char *engine, int exit_code, int elapsed_ms, const char *args);
int  learn_trigger_route_learn(void);
int  learn_trigger_param_tuner(void);
int  learn_auto_check(void);
int  learn_get_call_count(void);

/* scheduler.c */
int  scheduler_load(void);
int  scheduler_tick(void);
int  scheduler_next_wait(void);

/* event_watcher.c */
int  watcher_init(void);
void watcher_cleanup(void);
int  watcher_check(int index);
int  watcher_get_count(void);
HANDLE watcher_get_event(int index);

/* mcp_server.c */
int mcp_server_run(void);

/* qiyuan_server.c */
int  server_start(void);
void server_stop(void);
int  server_tick(void);

/* daemon.c */
int  daemon_start(const char *exe_path, const char *args);
int  daemon_tick(void);
void daemon_stop(void);

/* watch_dog.c */
void watchdog_beat(void);
int  watchdog_check_alive(void);

/* exe_mgr.c */
int  exe_scan_all(void);
int  exe_test(const char *name, char *result, int result_sz);
int  exe_call(const char *name, const char *args, char *result, int result_sz);
int  exe_get_count(void);
const char* exe_get_name(int idx);
void exe_report(void);

/* agent_core.c */
int  agent_init(AgentState *s);
int  agent_cleanup(AgentState *s);
int  agent_register_tools(void);

#endif /* QIYUAN_AGENT_H */
