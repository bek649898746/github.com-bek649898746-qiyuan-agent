/*
 * daemon.c — 守护进程 v7
 * 父进程监控子进程, 崩溃自动重启
 * seed=828 | 分阶段方案 Phase 7
 */
#include "qiyuan_agent.h"

#define MAX_RESTARTS_PER_MIN 5
#define RESTART_DELAY_MS 1000

typedef struct {
    PROCESS_INFORMATION pi;
    int    restart_count;
    time_t restart_window_start;
    int    running;
} DaemonState;

static DaemonState g_daemon = {0};

/* ─── 启动守护 ─── */
int daemon_start(const char *exe_path, const char *args) {
    memset(&g_daemon, 0, sizeof(g_daemon));
    g_daemon.restart_window_start = time(NULL);

    char cmd_line[1024];
    snprintf(cmd_line, sizeof(cmd_line), "\"%s\" %s", exe_path, args ? args : "");

    STARTUPINFOA si = { sizeof(si) };
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;

    if (!CreateProcessA(NULL, cmd_line, NULL, NULL, FALSE,
                         CREATE_NO_WINDOW, NULL, NULL, &si, &g_daemon.pi)) {
        return -1;
    }

    g_daemon.running = 1;
    return 0;
}

/* ─── 守护 Tick: 检查子进程 ─── */
int daemon_tick(void) {
    if (!g_daemon.running) return 0;

    DWORD exit_code;
    if (!GetExitCodeProcess(g_daemon.pi.hProcess, &exit_code)) return 0;

    if (exit_code != STILL_ACTIVE) {
        /* 子进程退出 → 检查重启限制 */
        time_t now = time(NULL);
        if (now - g_daemon.restart_window_start > 60) {
            g_daemon.restart_count = 0;
            g_daemon.restart_window_start = now;
        }

        if (g_daemon.restart_count < MAX_RESTARTS_PER_MIN) {
            g_daemon.restart_count++;
            printf("  [DAEMON] 子进程退出 (code=%lu), %d秒后重启 (%d/%d)\n",
                   exit_code, RESTART_DELAY_MS/1000,
                   g_daemon.restart_count, MAX_RESTARTS_PER_MIN);

            Sleep(RESTART_DELAY_MS);

            /* 重启 */
            CloseHandle(g_daemon.pi.hProcess);
            CloseHandle(g_daemon.pi.hThread);
            return daemon_start("C:\\Users\\Administrator\\Desktop\\grok-build\\engines\\qiyuan_agent.exe", "server");
        } else {
            printf("  [DAEMON] 重启次数超限 (%d/分钟), 停止守护\n",
                   MAX_RESTARTS_PER_MIN);
            g_daemon.running = 0;
            return -1;
        }
    }

    /* 子进程仍在运行 */
    return 1;
}

/* ─── 停止守护 ─── */
void daemon_stop(void) {
    if (g_daemon.running) {
        TerminateProcess(g_daemon.pi.hProcess, 0);
        WaitForSingleObject(g_daemon.pi.hProcess, 3000);
        CloseHandle(g_daemon.pi.hProcess);
        CloseHandle(g_daemon.pi.hThread);
        g_daemon.running = 0;
    }
}
