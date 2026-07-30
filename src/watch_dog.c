/*
 * watch_dog.c — 心跳监控 v7
 * 每30秒写 heartbeat.json, 外部检查 >60秒未更新 = 死
 * seed=828 | 分阶段方案 Phase 7
 */
#include "qiyuan_agent.h"

#define HEARTBEAT_FILE "memory\\heartbeat.json"
#define HEARTBEAT_INTERVAL 30

static time_t g_last_beat = 0;

/* ─── 写心跳 ─── */
void watchdog_beat(void) {
    time_t now = time(NULL);
    if (now - g_last_beat < HEARTBEAT_INTERVAL) return;

    CreateDirectoryA("memory", NULL);

    HANDLE h = CreateFileA(HEARTBEAT_FILE, GENERIC_WRITE,
                            FILE_SHARE_READ, NULL,
                            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return;

    char buf[256];
    char ts[32];
    strftime(ts, sizeof(ts), "%Y-%m-%dT%H:%M:%S", localtime(&now));

    int len = snprintf(buf, sizeof(buf),
        "{\"agent\":\"qiyuan-agent\",\"version\":\"%s\","
        "\"timestamp\":\"%s\",\"epoch\":%lld,\"status\":\"alive\"}\n",
        AGENT_VERSION, ts, (long long)now);

    DWORD written;
    WriteFile(h, buf, len, &written, NULL);
    CloseHandle(h);

    g_last_beat = now;
}

/* ─── 检查心跳是否过期 ─── */
int watchdog_check_alive(void) {
    HANDLE h = CreateFileA(HEARTBEAT_FILE, GENERIC_READ,
                            FILE_SHARE_READ, NULL,
                            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0; /* 从未写过 */

    char buf[256];
    DWORD read;
    if (!ReadFile(h, buf, sizeof(buf) - 1, &read, NULL) || read == 0) {
        CloseHandle(h);
        return 0;
    }
    buf[read] = '\0';
    CloseHandle(h);

    /* 提取 epoch */
    const char *ep = strstr(buf, "\"epoch\":");
    if (!ep) return 0;
    time_t beat_time = (time_t)atoll(ep + 8);
    time_t now = time(NULL);

    return (now - beat_time < 90) ? 1 : 0;
}
