/*
 * event_watcher.c — 文件变化监控 v5
 * ReadDirectoryChangesW 监控 call_log/ + tasks/
 * seed=828 | 分阶段方案 Phase 5
 */
#include "qiyuan_agent.h"

#define WATCH_DIR_COUNT 2

typedef struct {
    const wchar_t *path;
    HANDLE         hDir;
    OVERLAPPED     overlapped;
    char           buf[8192];
    DWORD          buf_len;
    int            active;
} DirWatch;

static DirWatch g_watches[WATCH_DIR_COUNT];
static char g_last_watch_file[256] = {0};
static DWORD g_last_watch_time = 0;

/* ─── 初始化文件监控 ─── */
int watcher_init(void) {
    wchar_t call_log_path[512], tasks_path[512];
    _snwprintf(call_log_path, 512, L"%S\\memory\\call_log\\", g_work_root);
    _snwprintf(tasks_path, 512, L"%S\\memory\\tasks\\", g_work_root);

    const wchar_t *paths[WATCH_DIR_COUNT] = {
        call_log_path, tasks_path
    };

    /* 确保目录存在 */
    CreateDirectoryW(L"C:\\Users\\Administrator\\Desktop\\grok-build\\memory\\tasks\\", NULL);

    for (int i = 0; i < WATCH_DIR_COUNT; i++) {
        DirWatch *w = &g_watches[i];
        memset(w, 0, sizeof(DirWatch));
        w->path = paths[i];

        w->hDir = CreateFileW(w->path,
                               FILE_LIST_DIRECTORY,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               NULL, OPEN_EXISTING,
                               FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED,
                               NULL);
        if (w->hDir == INVALID_HANDLE_VALUE) {
            w->active = 0;
            continue;
        }

        memset(&w->overlapped, 0, sizeof(w->overlapped));
        w->overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);

        /* 启动首次异步监控 */
        w->active = ReadDirectoryChangesW(
            w->hDir, w->buf, sizeof(w->buf), FALSE,
            FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE,
            NULL, &w->overlapped, NULL);

        /* 扫描已有文件 */
        wchar_t scan_path[512];
        _snwprintf(scan_path, 512, L"%s*", w->path);
        WIN32_FIND_DATAW fd;
        HANDLE hFind = FindFirstFileW(scan_path, &fd);
        if (hFind != INVALID_HANDLE_VALUE) {
            do {
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
                /* 转换为窄字符 */
                char fname[256];
                WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1,
                                    fname, 255, NULL, NULL);
                if (i == 0) {
                    /* call_log 已有文件 → 触发学习 */
                    learn_trigger_route_learn();
                } else if (i == 1 && strstr(fname, ".task")) {
                    /* tasks 已有文件 → 执行 */
                    char full_path[768];
                    _snprintf(full_path, 767, "%s\\memory\\tasks\\%s", g_work_root, fname);
                    full_path[767] = '\0';
                    HANDLE h = CreateFileA(full_path, GENERIC_READ,
                                           FILE_SHARE_READ, NULL,
                                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
                    if (h != INVALID_HANDLE_VALUE) {
                        char task_buf[4096];
                        DWORD read;
                        if (ReadFile(h, task_buf, sizeof(task_buf)-1, &read, NULL) && read > 0) {
                            task_buf[read] = '\0';
                            char engine[64] = {0}, args[512] = {0};
                            sscanf(task_buf, "%63s %511[^\r\n]", engine, args);
                            if (engine[0]) {
                                printf("  [SCAN] tasks: %s → %s %s\n", fname, engine, args);
                                char result[8192];
                                tool_execute(engine, args[0] ? args : "--test",
                                             result, sizeof(result), 30000);
                            }
                        }
                        CloseHandle(h);
                        DeleteFileA(full_path);
                    }
                }
            } while (FindNextFileW(hFind, &fd));
            FindClose(hFind);
        }
    }
    return 0;
}

/* ─── 获取监控事件句柄 ─── */
HANDLE watcher_get_event(int index) {
    if (index < 0 || index >= WATCH_DIR_COUNT) return NULL;
    if (!g_watches[index].active) return NULL;
    return g_watches[index].overlapped.hEvent;
}

int watcher_get_count(void) {
    return WATCH_DIR_COUNT;
}

/* ─── 检查文件变化 ─── */
int watcher_check(int index) {
    if (index < 0 || index >= WATCH_DIR_COUNT) return 0;

    DirWatch *w = &g_watches[index];
    if (!w->active) return 0;

    DWORD result = WaitForSingleObject(w->overlapped.hEvent, 0);
    if (result != WAIT_OBJECT_0) return 0;

    DWORD bytes;
    if (!GetOverlappedResult(w->hDir, &w->overlapped, &bytes, FALSE)) {
        /* 重启监控 */
        ResetEvent(w->overlapped.hEvent);
        w->active = ReadDirectoryChangesW(
            w->hDir, w->buf, sizeof(w->buf), FALSE,
            FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE,
            NULL, &w->overlapped, NULL);
        return 0;
    }

    /* 解析变化 */
    FILE_NOTIFY_INFORMATION *info = (FILE_NOTIFY_INFORMATION *)w->buf;
    int changed = 0;
    while (1) {
        if (info->Action == FILE_ACTION_ADDED ||
            info->Action == FILE_ACTION_MODIFIED) {
            changed = 1;

            /* 转换文件名 */
            char fname[256];
            int flen = info->FileNameLength / sizeof(wchar_t);
            if (flen > 255) flen = 255;
            WideCharToMultiByte(CP_UTF8, 0, info->FileName, flen,
                                fname, 255, NULL, NULL);
            fname[flen] = '\0';

            if (index == 0) {
                /* call_log changed → trigger route_learn (silent, suppress repeats < 3s) */
                DWORD now = GetTickCount();
                if (now - g_last_watch_time > 3000 || strcmp(g_last_watch_file, fname) != 0) {
                    printf("  [WATCH] call_log: %s\n", fname);
                    g_last_watch_time = now;
                    strncpy(g_last_watch_file, fname, 255); g_last_watch_file[255] = '\0';
                }
                learn_trigger_route_learn();
            } else if (index == 1) {
                /* tasks 新文件 → 触发引擎 */
                printf("  [WATCH] tasks: %s\n", fname);
                char full_path[512];
                snprintf(full_path, sizeof(full_path),
                         "C:\\Users\\Administrator\\Desktop\\grok-build\\memory\\tasks\\%s",
                         fname);
                /* 读任务文件内容作为引擎调用 */
                HANDLE h = CreateFileA(full_path, GENERIC_READ,
                                       FILE_SHARE_READ, NULL,
                                       OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
                if (h != INVALID_HANDLE_VALUE) {
                    char task_buf[4096];
                    DWORD read;
                    if (ReadFile(h, task_buf, sizeof(task_buf)-1, &read, NULL) && read > 0) {
                        task_buf[read] = '\0';
                        /* 第一行格式: engine args */
                        char engine[64] = {0}, args[512] = {0};
                        sscanf(task_buf, "%63s %511[^\r\n]", engine, args);
                        if (engine[0]) {
                            printf("  [TASK] 执行: %s %s\n", engine, args);
                            char result[8192];
                            tool_execute(engine, args[0] ? args : "--test",
                                         result, sizeof(result), 30000);
                        }
                    }
                    CloseHandle(h);
                    /* 处理完删除 */
                    DeleteFileA(full_path);
                }
            }
        }
        if (info->NextEntryOffset == 0) break;
        info = (FILE_NOTIFY_INFORMATION *)((char *)info + info->NextEntryOffset);
    }

    /* 重启监控 */
    ResetEvent(w->overlapped.hEvent);
    w->active = ReadDirectoryChangesW(
        w->hDir, w->buf, sizeof(w->buf), FALSE,
        FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE,
        NULL, &w->overlapped, NULL);

    return changed;
}

/* ─── 清理 ─── */
void watcher_cleanup(void) {
    for (int i = 0; i < WATCH_DIR_COUNT; i++) {
        DirWatch *w = &g_watches[i];
        if (w->hDir && w->hDir != INVALID_HANDLE_VALUE) {
            CancelIo(w->hDir);
            CloseHandle(w->hDir);
        }
        if (w->overlapped.hEvent) CloseHandle(w->overlapped.hEvent);
    }
}
