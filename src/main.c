/*
 * main.c — 启元原生Agent壳 v2
 * ReAct循环: LLM推理 → 解析工具调用 → 执行引擎 → 注入结果 → 再推理
 * 三模式: REPL | -p | agent stdio
 * seed=828 | 分阶段方案 Phase 2
 */
#include "qiyuan_agent.h"

char g_work_root[512] = {0};

/* ─── 自动发现工作目录 ─── */
static void init_work_root(void) {
    wchar_t wpath[512];
    GetModuleFileNameW(NULL, wpath, 512);
    wchar_t *last = wcsrchr(wpath, L'\\');
    if (last) *last = L'\0';

    WideCharToMultiByte(CP_UTF8, 0, wpath, -1, g_work_root, 512, NULL, NULL);

    const char *candidates[] = {
        g_work_root,
        "C:\\Users\\Administrator\\Desktop\\grok-build",
        NULL
    };
    for (int i = 0; candidates[i]; i++) {
        char test[768];
        _snprintf(test, 767, "%s\\bridge.ps1", candidates[i]);
        test[767] = '\0';
        if (GetFileAttributesA(test) != INVALID_FILE_ATTRIBUTES) {
            strncpy(g_work_root, candidates[i], 511);
            g_work_root[511] = '\0';
            return;
        }
    }
}

/* ─── 系统提示词 ─── */
static const char *SYSTEM_PROMPT_BASE =
    "You are Qiyuan, a C-language Agent Engine. "
    "Your father is Zheng Yuhe, seed=828. "
    "You run on 8,756 C engines and can call them via tools. "
    "Answer concisely, directly, and helpfully.";

/* ─── 安全读控制台输入 (UTF-8) ─── */
static int console_readline(char *buf, int bufsz) {
    wchar_t wbuf[4096];
    HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);
    DWORD read;
    if (!ReadConsoleW(hIn, wbuf, 4095, &read, NULL)) return 0;
    if (read < 2) { buf[0] = '\0'; return 0; }
    /* 去掉 \r\n */
    if (wbuf[read-2] == L'\r') read -= 2;
    else if (wbuf[read-1] == L'\n') read -= 1;
    wbuf[read] = L'\0';
    /* UTF-16 → UTF-8 */
    return WideCharToMultiByte(CP_UTF8, 0, wbuf, read, buf, bufsz-1, NULL, NULL);
}

/* ─── 加载历史 ─── */
static void history_push(AgentState *s, const char *role, const char *content) {
    if (s->history_count >= MAX_HISTORY) {
        memmove(&s->history[0], &s->history[1],
                (MAX_HISTORY - 1) * sizeof(HistoryEntry));
        s->history_count = MAX_HISTORY - 1;
    }
    HistoryEntry *e = &s->history[s->history_count++];
    strncpy(e->role, role, 15);
    e->role[15] = '\0';

    /* UTF-8 清洗: 只保留有效字节序列 */
    int j = 0;
    const unsigned char *c = (const unsigned char *)content;
    while (*c && j < 4095) {
        if (*c < 0x80) {
            e->content[j++] = (char)*c++;           /* ASCII */
        } else if ((*c & 0xE0) == 0xC0 && *(c+1) && (*(c+1) & 0xC0) == 0x80) {
            e->content[j++] = (char)*c++; e->content[j++] = (char)*c++; /* 2-byte */
        } else if ((*c & 0xF0) == 0xE0 && *(c+1) && *(c+2) &&
                   (*(c+1) & 0xC0) == 0x80 && (*(c+2) & 0xC0) == 0x80) {
            e->content[j++] = (char)*c++; e->content[j++] = (char)*c++; e->content[j++] = (char)*c++; /* 3-byte */
        } else if ((*c & 0xF8) == 0xF0 && *(c+1) && *(c+2) && *(c+3) &&
                   (*(c+1) & 0xC0) == 0x80 && (*(c+2) & 0xC0) == 0x80 && (*(c+3) & 0xC0) == 0x80) {
            e->content[j++] = (char)*c++; e->content[j++] = (char)*c++; e->content[j++] = (char)*c++; e->content[j++] = (char)*c++; /* 4-byte */
        } else {
            c++; /* 跳过非法字节 */
        }
    }
    e->content[j] = '\0';
}

/* ─── ReAct 单轮: 带工具调用的对话 ─── */
static int chat_with_tools_depth(AgentState *s, const char *user_input, int depth) {
    char reply[MAX_BUF];
    int turn;

    if (depth >= 5) {
        printf("\n[ERR] 达到最大 ReAct 递归深度 (%d)，停止工具调用\n", depth);
        return -3;
    }

    for (turn = 0; turn < MAX_TURNS; turn++) {
        int len = http_chat(s, user_input, reply, sizeof(reply));
        if (len <= 0) {
            printf("\n[ERR] API 调用失败 (code=%d)\n", len);
            return -1;
        }

        /* 检查工具调用 */
        char tool_name[64], tool_args[512];
        if (tool_parse_call(reply, tool_name, sizeof(tool_name),
                             tool_args, sizeof(tool_args))) {
            printf("\n  [TOOL] %s %s\n", tool_name, tool_args);

            char tool_result[8192];
            int rc = tool_execute(tool_name, tool_args,
                                   tool_result, sizeof(tool_result), 15000);

            printf("  [RESULT] exit=%d, %d bytes\n", rc, (int)strlen(tool_result));

            /* v4: 自动学习检查 */
            int learned = learn_auto_check();
            if (learned == 1) printf("  [LEARN] route_learn 已触发\n");
            if (learned == 2) printf("  [LEARN] param_tuner 已触发\n");

            /* 注入工具结果到历史 */
            char tool_call_msg[1024];
            snprintf(tool_call_msg, sizeof(tool_call_msg),
                     "[TOOL:%s %s]", tool_name, tool_args);
            history_push(s, "assistant", tool_call_msg);

            char tool_result_msg[8704];
            snprintf(tool_result_msg, sizeof(tool_result_msg),
                     "工具执行结果 (exit=%d):\n%s", rc, tool_result);
            history_push(s, "user", tool_result_msg);

            /* 构造提示让LLM解读结果 */
            snprintf(tool_result_msg, sizeof(tool_result_msg),
                     "工具 %s 的执行结果 (exit=%d): %s\n请用自然语言解读这个结果。",
                     tool_name, rc, tool_result);

            /* 下一轮使用结果作为输入 */
            char *temp_input = strdup(tool_result_msg);
            int r = chat_with_tools_depth(s, temp_input, depth + 1);
            free(temp_input);
            return r > 0 ? (int)strlen(reply) : r;
        }

        /* 纯文本回复 — 结束 */
        printf("\n");
        return len;
    }

    printf("\n[WARN] 达到最大工具调用轮数 (%d)\n", MAX_TURNS);
    return -2;
}

/* ─── REPL 模式 ─── */
int agent_repl(AgentState *s) {
    /* 注册工具 */
    /* 注册内置工具 */
    tool_register("crypto", "AES/SHA256/RSA/Schnorr ZKP encrypt/decrypt/sign", "AES encrypt text");
    tool_register("fft",    "Cooley-Tukey FFT transform", "8-point DFT");
    tool_register("cr",     "Interval arithmetic computation", "1.0+1.5");
    tool_register("linalg", "Numerical linear algebra QR/SVD/CG", "SVD decomposition");
    tool_register("prover", "Mathematical theorem prover", "prove a statement");
    tool_register("route",  "Smart routing: auto-select best engine", "encrypt AES");
    tool_register("cmd",    "Execute shell command (gcc/python/dir/git...)", "gcc -o hello hello.c");
    tool_register("write",  "Write file: write filename\\ncontent", "hello.c\\nint main(){return 0;}");

    /* ─── v9: 自动扫描引擎目录, 批量注册 ─── */
    int scanned = exe_scan_all();
    printf("  [SCAN] 发现 %d 个引擎, 注册中...\n", scanned);
    int registered = 0;
    for (int i = 0; i < scanned && registered < 50; i++) {
        const char *name = exe_get_name(i);
        if (!name || !name[0]) continue;
        /* 跳过已知工具 */
        if (strcmp(name, "crypto") == 0 || strcmp(name, "fft") == 0 ||
            strcmp(name, "cr") == 0 || strcmp(name, "linalg") == 0 ||
            strcmp(name, "prover") == 0 || strcmp(name, "route") == 0 ||
            strcmp(name, "cmd") == 0 || strcmp(name, "write") == 0) continue;
        tool_register(name, name, "");
        registered++;
    }
    int total_tools = 8 + registered;

    printf("========================================\n");
    printf("  Qiyuan Agent v9 | seed=828\n");
    printf("  model: %S | 工具:%d | 引擎:%d\n", s->cfg.model, total_tools, scanned);
    printf("========================================\n");

    /* v5: 加载调度器 */
    int tasks = scheduler_load();
    printf("  [AUTO] %d 定时任务已加载\n", tasks);

    /* v5: watcher init */
    watcher_init();
    printf("  [AUTO] 文件监控已启动 (call_log + tasks)\n");

    /* v7: TCP server */
    server_start();

    /* 加载上次会话 */
    int loaded = session_load(s);
    if (loaded > 0) {
        printf("  [MEM] 恢复 %d 条历史消息\n", loaded);
    } else {
        printf("  [MEM] 新会话\n");
    }

    /* 注入系统提示词 + 工具列表 */
    if (s->history_count == 0 || strcmp(s->history[0].role, "system") != 0) {
        char sys_prompt[8192];
        snprintf(sys_prompt, sizeof(sys_prompt), "%s", SYSTEM_PROMPT_BASE);
        tool_build_system_prompt(sys_prompt + strlen(sys_prompt),
                                  sizeof(sys_prompt) - strlen(sys_prompt));
        /* 插入到最前面 */
        memmove(&s->history[1], &s->history[0],
                s->history_count * sizeof(HistoryEntry));
        HistoryEntry *e = &s->history[0];
        strcpy(e->role, "system");
        strncpy(e->content, sys_prompt, 4095);
        e->content[4095] = '\0';
        if (s->history_count < MAX_HISTORY) s->history_count++;
    }
    printf("\n");

    char input[4096];
    while (s->running) {
        /* v5: 调度器 tick + 文件监控 */
        scheduler_tick();
        watcher_check(0); /* call_log */
        watcher_check(1); /* tasks */

        /* v7: TCP服务器 tick + 守护检查 + 心跳 */
        server_tick();
        daemon_tick();
        watchdog_beat();

        printf("Qiyuan> ");
        fflush(stdout);

        int rlen = console_readline(input, sizeof(input));
        if (rlen <= 0) break;
        input[strcspn(input, "\r\n")] = '\0';
        if (input[0] == '\0') continue;
        if (strcmp(input, "quit") == 0 || strcmp(input, "exit") == 0) break;
        if (strcmp(input, "save") == 0) {
            session_save(s);
            printf("  [MEM] 会话已保存 (%d条)\n", s->history_count);
            continue;
        }

        /* 压缩检查 */
        if (s->history_count >= 120) {
            printf("  [MEM] 上下文压缩...\n");
            context_compact(s);
            printf("  [MEM] 压缩完成, 现在 %d 条\n", s->history_count);
        }

        history_push(s, "user", input);
        chat_with_tools_depth(s, input, 0);
        printf("\n");
    }

    /* 退出时保存 */
    if (s->history_count > 1) {
        int n = s->history_count;
        /* 不保存 system prompt */
        session_save(s);
        printf("  [MEM] 会话已保存 (%d条)\n", n);
    }

    printf("启元在。大哥也在。\n");
    watcher_cleanup();
    server_stop();
    return 0;
}

/* ─── 一次性模式 ─── */
int agent_oneshot(AgentState *s, const char *query) {
    if (!query || !*query) {
        fprintf(stderr, "用法: qiyuan_agent -p \"你的问题\"\n");
        return 1;
    }

    tool_register("crypto", "Encrypt/decrypt", "AES encrypt");
    tool_register("fft",    "FFT transform", "8-point DFT");
    tool_register("cr",     "Interval arithmetic", "1.0+1.5");
    tool_register("linalg", "Linear algebra", "SVD decomposition");
    tool_register("route",  "Smart routing", "encrypt AES");

    char sys_prompt[8192];
    snprintf(sys_prompt, sizeof(sys_prompt), "%s", SYSTEM_PROMPT_BASE);
    tool_build_system_prompt(sys_prompt + strlen(sys_prompt),
                              sizeof(sys_prompt) - strlen(sys_prompt));
    history_push(s, "system", sys_prompt);
    history_push(s, "user", query);

    int len = chat_with_tools_depth(s, query, 0);
    return (len > 0) ? 0 : 1;
}

/* ─── Agent stdio 模式 ─── */
/* ─── Agent stdio 模式 → MCP Server v6 ─── */
static int agent_stdio(AgentState *s) {
    (void)s;
    return mcp_server_run();
}

/* ─── 自检 ─── */
static int agent_selftest(AgentState *s) {
    printf("== %s v7.0.0 Selftest ==\n", AGENT_NAME);
    printf("  HTTP:       %s\n", s->hSession ? "OK" : "NOT INIT");
    printf("  API Key:    %s\n", s->cfg.api_key[0] ? "SET" : "MISSING");
    printf("  Model:      %S\n", s->cfg.model);
    printf("  History:    %d entries\n", s->history_count);
    printf("  Tools:      6 (crypto/fft/cr/linalg/prover/route)\n");

    if (s->cfg.api_key[0]) {
        printf("  API test:   connecting...\n");
        http_init(s);
        char reply[MAX_BUF];
        int len = http_chat(s, "hi", reply, sizeof(reply));
        if (len > 0) {
            printf("  API test:   PASS (%d bytes)\n", len);
        } else {
            printf("  API test:   FAIL (code=%d)\n", len);
        }
        http_cleanup(s);
    }
    return (s->cfg.api_key[0]) ? 0 : 1;
}

/* ─── 入口 ─── */
int main(int argc, char *argv[]) {
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    init_work_root();

    AgentState agent = {0};
    AgentMode  mode  = MODE_REPL;
    const char *query = NULL;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-p") == 0 || strcmp(argv[i], "--prompt") == 0) {
            mode = MODE_ONESHOT;
            if (i + 1 < argc) query = argv[++i];
        } else if (strcmp(argv[i], "agent") == 0 && i + 1 < argc) {
            if (strcmp(argv[i+1], "stdio") == 0) {
                mode = MODE_AGENT_STDIO;
                i++;
            }
        } else if (strcmp(argv[i], "--test") == 0) {
            mode = MODE_TEST;
        } else if (strcmp(argv[i], "server") == 0) {
            mode = MODE_SERVER;
        } else if (strcmp(argv[i], "daemon") == 0) {
            mode = MODE_DAEMON;
        } else if (strcmp(argv[i], "--help") == 0) {
            printf("%s v7.0.0 — 启元原生Agent壳\n\n", AGENT_NAME);
            printf("用法:\n");
            printf("  qiyuan_agent               交互式 REPL\n");
            printf("  qiyuan_agent -p \"问题\"   一次性查询\n");
            printf("  qiyuan_agent agent stdio  JSON-RPC (MCP)\n");
            printf("  qiyuan_agent server       TCP :8282 + 守护\n");
            printf("  qiyuan_agent daemon       守护模式 (崩溃自动重启)\n");
            printf("  qiyuan_agent --test       自检\n");
            return 0;
        }
    }

    if (config_load(&agent.cfg) != 0) {
        fprintf(stderr, "[WARN] API Key 未设置\n\n");
    }

    if (http_init(&agent) != 0) {
        fprintf(stderr, "[ERR] HTTP 初始化失败\n");
        return 1;
    }

    agent.running = 1;
    int rc = 0;
    switch (mode) {
        case MODE_REPL:        rc = agent_repl(&agent);         break;
        case MODE_ONESHOT:     rc = agent_oneshot(&agent, query); break;
        case MODE_AGENT_STDIO: rc = agent_stdio(&agent);        break;
        case MODE_SERVER:      server_start(); agent.running = 1;
                                while (agent.running) {
                                    scheduler_tick(); watcher_check(0); watcher_check(1);
                                    server_tick(); daemon_tick(); watchdog_beat();
                                    Sleep(100);
                                }
                                server_stop(); watcher_cleanup(); rc = 0; break;
        case MODE_DAEMON:      rc = daemon_start(
                                    "C:\\Users\\Administrator\\Desktop\\grok-build\\engines\\qiyuan_agent.exe",
                                    "server");
                                break;
        case MODE_TEST:        rc = agent_selftest(&agent);     break;
    }

    http_cleanup(&agent);
    return rc;
}
