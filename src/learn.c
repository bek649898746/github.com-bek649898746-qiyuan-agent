/*
 * learn.c — 自我学习 v4
 * call_log写入 + route_learn触发 + param_tuner
 * seed=828 | 分阶段方案 Phase 4
 */
#include "qiyuan_agent.h"

#define CALL_LOG_DIR "memory\\call_log"

static char call_log_full[512];
static char route_learn_path[512];
static char param_tuner_path[512];

static void learn_init_paths(void) {
    _snprintf(call_log_full, 511, "%s\\%s", g_work_root, CALL_LOG_DIR); call_log_full[511] = '\0';
    _snprintf(route_learn_path, 511, "%s\\engines\\route_learn.exe", g_work_root); route_learn_path[511] = '\0';
    _snprintf(param_tuner_path, 511, "%s\\engines\\param_tuner.exe", g_work_root); param_tuner_path[511] = '\0';
}

static int g_call_count = 0;

/* ─── 写入 call_log ─── */
int learn_log_call(const char *engine, int exit_code, int elapsed_ms,
                    const char *args) {
    if (call_log_full[0] == '\0') learn_init_paths();
    CreateDirectoryA(call_log_full, NULL);

    char path[512];
    char ts[32];
    time_t now = time(NULL);
    strftime(ts, sizeof(ts), "%Y%m%d-%H%M%S", localtime(&now));
    _snprintf(path, 511, "%s\\call_%s.json", call_log_full, ts); path[511] = '\0';

    HANDLE h = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return -1;

    char json[2048];
    int success = (exit_code == 0) ? 1 : 0;
    int len = snprintf(json, sizeof(json),
        "{\"id\":\"call_%s\",\"timestamp\":\"%s\","
        "\"engine\":\"%s\",\"args\":[\"%s\"],"
        "\"exit\":%d,\"elapsed_ms\":%d,\"output_summary\":\"agent v4\","
        "\"success\":%s}\r\n",
        ts, ts, engine, args ? args : "",
        exit_code, elapsed_ms, success ? "true" : "false");

    DWORD written;
    WriteFile(h, json, len, &written, NULL);
    CloseHandle(h);

    g_call_count++;
    return 0;
}

/* ─── 触发 route_learn ─── */
int learn_trigger_route_learn(void) {
    if (route_learn_path[0] == '\0') learn_init_paths();

    STARTUPINFOW si = { sizeof(si) };
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;

    wchar_t cmd[512];
    _snwprintf(cmd, 512, L"\"%S\"", route_learn_path);

    PROCESS_INFORMATION pi = {0};
    if (!CreateProcessW(NULL, cmd, NULL, NULL, FALSE,
                         CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        return -1;
    }

    WaitForSingleObject(pi.hProcess, 30000);
    DWORD exit_code = 0;
    GetExitCodeProcess(pi.hProcess, &exit_code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);

    return (int)exit_code;
}

/* ─── 触发 param_tuner ─── */
int learn_trigger_param_tuner(void) {
    if (param_tuner_path[0] == '\0') learn_init_paths();

    STARTUPINFOW si = { sizeof(si) };
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;

    wchar_t cmd[512];
    _snwprintf(cmd, 512, L"\"%S\"", param_tuner_path);

    PROCESS_INFORMATION pi = {0};
    if (!CreateProcessW(NULL, cmd, NULL, NULL, FALSE,
                         CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        return -1;
    }

    WaitForSingleObject(pi.hProcess, 30000);
    DWORD exit_code = 0;
    GetExitCodeProcess(pi.hProcess, &exit_code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);

    return (int)exit_code;
}

/* ─── 自动学习检查 ─── */
/* 返回: 0=无操作, 1=触发了route_learn, 2=触发了param_tuner */
int learn_auto_check(void) {
    if (g_call_count > 0 && g_call_count % 10 == 0) {
        learn_trigger_route_learn();
        if (g_call_count >= 50) {
            learn_trigger_param_tuner();
            return 2;
        }
        return 1;
    }
    return 0;
}

int learn_get_call_count(void) {
    return g_call_count;
}
