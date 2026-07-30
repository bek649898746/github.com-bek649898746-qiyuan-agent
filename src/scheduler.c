/*
 * scheduler.c — 定时任务引擎 v5
 * 读 scheduler.conf，按间隔触发任务
 * seed=828 | 分阶段方案 Phase 5
 */
#include "qiyuan_agent.h"

#define MAX_TASKS 16
#define SCHEDULER_CONF "scheduler.conf"

typedef struct {
    char   name[64];
    char   command[512];
    int    interval_sec;
    time_t last_run;
} ScheduledTask;

static ScheduledTask g_tasks[MAX_TASKS];
static int g_task_count = 0;
static int g_scheduler_running = 0;

/* ─── 加载调度配置 ─── */
int scheduler_load(void) {
    g_task_count = 0;

    /* 内置默认任务 */
    ScheduledTask defaults[] = {
        {"route_learn",  "engines\\route_learn.exe",  300},  /* 5min */
        {"param_tuner",  "engines\\param_tuner.exe",   600},  /* 10min */
        {"state_sync",   "engines\\state_sync.exe",    900},  /* 15min */
        {"knowledge",    "engines\\route_memory.exe", 1200},  /* 20min */
    };

    for (int i = 0; i < 4 && g_task_count < MAX_TASKS; i++) {
        g_tasks[g_task_count] = defaults[i];
        g_tasks[g_task_count].last_run = time(NULL); /* 不立即触发 */
        g_task_count++;
    }

    /* 读自定义配置 */
    FILE *f = fopen(SCHEDULER_CONF, "r");
    if (!f) return g_task_count;

    char line[512];
    while (fgets(line, sizeof(line), f) && g_task_count < MAX_TASKS) {
        line[strcspn(line, "\r\n")] = '\0';
        if (line[0] == '#' || line[0] == '\0') continue;

        char name[64] = {0}, cmd[512] = {0};
        int sec = 0;
        if (sscanf(line, "%d %63s %511[^\r\n]", &sec, name, cmd) >= 2) {
            memcpy(g_tasks[g_task_count].name, name, 63);
            g_tasks[g_task_count].name[63] = '\0';
            if (cmd[0]) {
                memcpy(g_tasks[g_task_count].command, cmd, 511);
                g_tasks[g_task_count].command[511] = '\0';
            } else {
                snprintf(g_tasks[g_task_count].command, 511,
                         "engines\\%s.exe", name);
            }
            g_tasks[g_task_count].interval_sec = sec;
            g_tasks[g_task_count].last_run = time(NULL); /* 不立即触发 */
            g_task_count++;
        }
    }
    fclose(f);

    g_scheduler_running = 1;
    return g_task_count;
}

/* ─── 执行一个调度任务 ─── */
static int scheduler_run_task(ScheduledTask *t) {
    /* 静默执行，不输出噪音 */

    STARTUPINFOW si = { sizeof(si) };
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;

    wchar_t wcmd[1024];
    MultiByteToWideChar(CP_UTF8, 0, t->command, -1, wcmd, 1024);

    PROCESS_INFORMATION pi = {0};
    if (!CreateProcessW(NULL, wcmd, NULL, NULL, FALSE,
                         CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        return -1;
    }

    WaitForSingleObject(pi.hProcess, 30000);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);

    t->last_run = time(NULL);
    return 0;
}

/* ─── 主循环 Tick: 检查并触发到期任务 ─── */
int scheduler_tick(void) {
    if (!g_scheduler_running) return 0;

    time_t now = time(NULL);
    int fired = 0;

    for (int i = 0; i < g_task_count; i++) {
        ScheduledTask *t = &g_tasks[i];
        if (now - t->last_run >= t->interval_sec) {
            scheduler_run_task(t);
            fired++;
        }
    }

    return fired;
}

/* ─── 等待到下一个任务的时间 (秒) ─── */
int scheduler_next_wait(void) {
    if (!g_scheduler_running) return 60;

    time_t now = time(NULL);
    int min_wait = 3600;

    for (int i = 0; i < g_task_count; i++) {
        ScheduledTask *t = &g_tasks[i];
        int remaining = t->interval_sec - (int)(now - t->last_run);
        if (remaining < 0) remaining = 0;
        if (remaining < min_wait) min_wait = remaining;
    }

    return min_wait > 0 ? min_wait : 1;
}
