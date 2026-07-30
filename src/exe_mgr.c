/*
 * exe_mgr.c — EXE Manager: scan/test/call
 * auto-discovers engines in grok-build/engines/ + .openclaw/
 */
#include "qiyuan_agent.h"

#define MAX_EXE_FOUND 100
static char g_exe_list[MAX_EXE_FOUND][256];
static int g_exe_count = 0;

/* ─── 扫描引擎目录 ─── */
int exe_scan(const char *dir_path) {
    g_exe_count = 0;
    char pattern[512];
    snprintf(pattern, sizeof(pattern), "%s\\*.exe", dir_path);

    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;

    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        char *dot = strrchr(fd.cFileName, '.');
        if (dot) *dot = '\0'; /* strip .exe */
        if (g_exe_count < MAX_EXE_FOUND) {
            int n = (int)strlen(fd.cFileName); if(n>255)n=255;
            memcpy(g_exe_list[g_exe_count], fd.cFileName, n);
            g_exe_list[g_exe_count][n] = '\0';
            g_exe_count++;
        }
        if (dot) *dot = '.'; /* restore */
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    return g_exe_count;
}

/* ─── 扫描所有已知路径 ─── */
int exe_scan_all(void) {
    g_exe_count = 0;
    /* try multiple paths */
    printf("Scanning engines...\n");
    exe_scan("C:\\Users\\Administrator\\Desktop\\grok-build\\engines");
    printf("Found: %d EXE\n", g_exe_count);
    exe_scan("C:\\Users\\Administrator\\.openclaw\\workspace\\compiler");
    if (g_exe_count == 0) {
        char eng_path[768];
        _snprintf(eng_path, 767, "%s\\engines", g_work_root); eng_path[767] = '\0';
        exe_scan(eng_path);
    }
    return g_exe_count;
}

/* ─── 测试一个引擎 ─── */
int exe_test(const char *name, char *result, int result_sz) {
    return tool_execute(name, "--test", result, result_sz, 15000);
}

/* ─── 调用引擎 ─── */
int exe_call(const char *name, const char *args, char *result, int result_sz) {
    return tool_execute(name, args, result, result_sz, 15000);
}

/* ─── 打印扫描结果 ─── */
void exe_report(void) {
    printf("=== EXE Engine Report ===\n");
    printf("Total found: %d\n\n", g_exe_count);

    /* quick health check: top 10 */
    int tested = 0;
    for (int i = 0; i < g_exe_count && tested < 10; i++) {
        char result[1024] = {0};
        int rc = exe_test(g_exe_list[i], result, sizeof(result));
        printf("  %-30s  exit=%d  %s\n", g_exe_list[i], rc, rc == 0 ? "OK" : "FAIL");
        if (rc == 0) tested++;
    }
    printf("\n");
}

int exe_get_count(void) { return g_exe_count; }
const char* exe_get_name(int idx) { return idx < g_exe_count ? g_exe_list[idx] : NULL; }
