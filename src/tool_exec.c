/*
 * tool_exec.c — 引擎工具调度
 * CreateProcess bridge.ps1 + cmd + write 工具
 * v8 | seed=828
 */
#include "qiyuan_agent.h"

/* ─── write 工具: 直接写文件 ─── */
static int tool_exec_write(const char *args, char *result, int result_sz) {
    const char *nl = strchr(args, '\n');
    char fname[512];

    if (nl) {
        int nlen = (int)(nl - args);
        if (nlen > 250) nlen = 250;
        snprintf(fname, sizeof(fname), "scratch\\%.*s", nlen, args);
    } else {
        snprintf(result, result_sz, "[ERR] write: filename\\ncontent");
        return -1;
    }

    /* 用绝对路径确保可靠性 */
    char abs_path[768];
    if (GetFileAttributesA("C:\\Users\\Administrator\\Desktop\\grok-build") != INVALID_FILE_ATTRIBUTES) {
        _snprintf(abs_path, 767, "C:\\Users\\Administrator\\Desktop\\grok-build\\%s", fname);
    } else {
        _snprintf(abs_path, 767, "%s\\%s", g_work_root, fname);
    }
    abs_path[767] = '\0';

    CreateDirectoryA("scratch", NULL);

    HANDLE h = CreateFileA(abs_path, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        /* 回退到当前目录 */
        h = CreateFileA(fname, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                        CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    }
    if (h == INVALID_HANDLE_VALUE) {
        snprintf(result, result_sz, "[ERR] %s failed: %lu", fname, GetLastError());
        return -1;
    }

    const char *content = nl + 1;
    DWORD len = (DWORD)strlen(content);
    DWORD written;
    WriteFile(h, content, len, &written, NULL);
    CloseHandle(h);

    snprintf(result, result_sz, "OK: %s (%lu bytes)", abs_path, written);
    return 0;
}

/* ─── cmd 工具: 直接执行 shell 命令 (白名单限制) ─── */
static int tool_exec_cmd(const char *args, char *result, int result_sz, int timeout_ms) {
    if (!args || !args[0]) {
        snprintf(result, result_sz, "[ERR] cmd: no arguments");
        return -1;
    }

    /* ─── 安全白名单 ─── */
    static const char *ALLOWED[] = {
        "gcc", "g++", "cl", "clang", "make", "nmake", "msbuild",
        "python", "python3", "node", "dir", "type", "echo", "copy",
        "move", "mkdir", "rmdir", "cd", "set", "findstr",
        "git", "where", "whoami", "hostname", "ver", "date", "time",
        "systeminfo", "tasklist",
        NULL
    };

    /* 提取命令的第一词 */
    char first_word[64] = {0};
    const char *p = args;
    while (*p == ' ') p++;
    int i = 0;
    while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n' && i < 63)
        first_word[i++] = *p++;
    first_word[i] = '\0';

    /* 检查白名单 */
    int allowed = 0;
    for (int j = 0; ALLOWED[j]; j++) {
        if (strcmp(first_word, ALLOWED[j]) == 0) { allowed = 1; break; }
    }
    if (!allowed) {
        snprintf(result, result_sz,
            "[ERR] cmd '%s' not allowed. Allowed: gcc, python, dir, type, git, ...", first_word);
        return -1;
    }

    /* 检查危险模式 */
    if (strstr(args, "..\\..") || strstr(args, "../../") ||
        strstr(args, "del /") || strstr(args, "format ") ||
        strstr(args, "shutdown") || strstr(args, "reg ") ||
        strstr(args, "rm -rf")) {
        snprintf(result, result_sz, "[ERR] dangerous pattern blocked");
        return -1;
    }

    HANDLE hRead, hWrite;
    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
    if (!CreatePipe(&hRead, &hWrite, &sa, 0)) {
        snprintf(result, result_sz, "[ERR] pipe: %lu", GetLastError());
        return -1;
    }
    SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOA si = { sizeof(si) };
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.hStdOutput = hWrite;
    si.hStdError  = hWrite;
    si.wShowWindow = SW_HIDE;

    char cmdline[4096];
    /* cd to scratch dir first so gcc output goes there */
    snprintf(cmdline, sizeof(cmdline), "cmd /c cd scratch 2>nul & %s 2>&1", args);

    PROCESS_INFORMATION pi = {0};
    if (!CreateProcessA(NULL, cmdline, NULL, NULL, TRUE,
                         CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        CloseHandle(hRead); CloseHandle(hWrite);
        snprintf(result, result_sz, "[ERR] %s: %lu", args, GetLastError());
        return -1;
    }
    CloseHandle(hWrite);

    int total = 0;
    DWORD start = GetTickCount();
    while (total < result_sz - 1) {
        DWORD avail = 0;
        if (!PeekNamedPipe(hRead, NULL, 0, NULL, &avail, NULL)) break;
        if (avail > 0) {
            DWORD to_read = avail;
            if (total + to_read >= (DWORD)(result_sz - 1)) to_read = result_sz - 1 - total;
            DWORD read = 0;
            if (ReadFile(hRead, result + total, to_read, &read, NULL)) total += read;
        } else {
            DWORD exit_code;
            if (GetExitCodeProcess(pi.hProcess, &exit_code) && exit_code != STILL_ACTIVE) break;
            Sleep(50);
            if (GetTickCount() - start > (DWORD)timeout_ms) break;
        }
    }
    result[total] = '\0';

    DWORD exit_code = 0;
    WaitForSingleObject(pi.hProcess, 1000);
    GetExitCodeProcess(pi.hProcess, &exit_code);

    CloseHandle(hRead);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return (int)exit_code;
}

/* ─── 工具执行: 直连引擎 (v8: 无bridge.ps1依赖) ─── */
int tool_execute(const char *engine, const char *args,
                  char *result, int result_sz, int timeout_ms) {
    if (strcmp(engine, "cmd") == 0)
        return tool_exec_cmd(args, result, result_sz, timeout_ms);
    if (strcmp(engine, "write") == 0)
        return tool_exec_write(args, result, result_sz);

    /* ─── 直连引擎: 扫描 engines/ 和 compiler/ 目录找 .exe ─── */
    HANDLE hRead, hWrite;
    SECURITY_ATTRIBUTES sa = { sizeof(sa), NULL, TRUE };
    if (!CreatePipe(&hRead, &hWrite, &sa, 0)) {
        snprintf(result, result_sz, "[ERR] pipe: %lu", GetLastError());
        return -1;
    }
    SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOA si = { sizeof(si) };
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.hStdOutput = hWrite;
    si.hStdError  = hWrite;
    si.wShowWindow = SW_HIDE;

    PROCESS_INFORMATION pi = {0};

    /* 构建命令行: "dir\name.exe" args */
    char cmdline[4096];
    char paths_to_try[4][512];
    int path_count = 0;

    /* 1. grok-build engines/ */
    _snprintf(paths_to_try[path_count], 511,
        "C:\\Users\\Administrator\\Desktop\\grok-build\\engines\\%s.exe", engine);
    path_count++;

    /* 2. old compiler/ */
    _snprintf(paths_to_try[path_count], 511,
        "C:\\Users\\Administrator\\.openclaw\\workspace\\compiler\\%s.exe", engine);
    path_count++;

    /* 3. work_root engines/ */
    _snprintf(paths_to_try[path_count], 511,
        "%s\\engines\\%s.exe", g_work_root, engine);
    path_count++;

    int launched = 0;
    for (int i = 0; i < path_count; i++) {
        snprintf(cmdline, sizeof(cmdline), "\"%s\" %s",
                 paths_to_try[i], args && args[0] && strcmp(args, "--test") != 0 ? args : "");
        if (CreateProcessA(NULL, cmdline, NULL, NULL, TRUE,
                            CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
            launched = 1;
            break;
        }
    }

    if (!launched) {
        /* fallback: bridge.ps1 (PowerShell) */
        wchar_t wcmd[4096];
        _snwprintf(wcmd, 4096,
            L"powershell.exe -NoProfile -ExecutionPolicy Bypass "
            L"-File \"%S\\bridge.ps1\" %S %S",
            g_work_root, engine, args ? args : "");
        STARTUPINFOW siw = { sizeof(siw) };
        siw.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        siw.hStdOutput = hWrite;
        siw.hStdError  = hWrite;
        siw.wShowWindow = SW_HIDE;
        PROCESS_INFORMATION piw = {0};
        if (!CreateProcessW(NULL, wcmd, NULL, NULL, TRUE,
                             CREATE_NO_WINDOW, NULL, NULL, &siw, &piw)) {
            CloseHandle(hRead); CloseHandle(hWrite);
            snprintf(result, result_sz, "[ERR] engine '%s' not found in engines/ or compiler/", engine);
            return -2;
        }
        /* copy back so cleanup uses correct handles */
        pi.hProcess = piw.hProcess;
        pi.hThread = piw.hThread;
    }
    CloseHandle(hWrite);

    /* 读取输出 */
    int total = 0;
    DWORD start = GetTickCount();
    while (total < result_sz - 1) {
        DWORD avail = 0;
        if (!PeekNamedPipe(hRead, NULL, 0, NULL, &avail, NULL)) break;
        if (avail > 0) {
            DWORD to_read = avail;
            if (total + to_read >= (DWORD)(result_sz - 1)) to_read = result_sz - 1 - total;
            DWORD read = 0;
            if (ReadFile(hRead, result + total, to_read, &read, NULL)) total += read;
        } else {
            DWORD exit_code;
            if (GetExitCodeProcess(pi.hProcess, &exit_code) && exit_code != STILL_ACTIVE) break;
            Sleep(50);
            if (GetTickCount() - start > (DWORD)timeout_ms) break;
        }
    }
    result[total] = '\0';
    if (GetTickCount() - start > (DWORD)timeout_ms) {
        TerminateProcess(pi.hProcess, 1);
        snprintf(result + total, result_sz - total,
                 "\n[TIMEOUT] killed after %dms", timeout_ms);
    }
    DWORD exit_code = 0;
    WaitForSingleObject(pi.hProcess, 1000);
    GetExitCodeProcess(pi.hProcess, &exit_code);

    int elapsed = (int)(GetTickCount() - start);
    learn_log_call(engine, (int)exit_code, elapsed, args);

    CloseHandle(hRead);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return (int)exit_code;
}

/* ─── 工具注册表 ─── */
typedef struct {
    const char *name;
    const char *description;
    const char *usage;
} ToolDef;

#define MAX_TOOLS 32

static ToolDef g_tools[MAX_TOOLS];
static int g_tool_count = 0;

void tool_register(const char *name, const char *desc, const char *usage) {
    if (g_tool_count >= MAX_TOOLS) return;
    g_tools[g_tool_count].name        = name;
    g_tools[g_tool_count].description = desc;
    g_tools[g_tool_count].usage       = usage;
    g_tool_count++;
}

int tool_build_system_prompt(char *buf, int buf_sz) {
    int pos = 0;
    pos += snprintf(buf + pos, buf_sz - pos,
        "\n\n## Tools (call ONLY for explicit computation requests)\n"
        "Format: [TOOL:name args]. For write tool, args = filename\\ncontent.\n\n"
        "[TOOL:write hello.c\\nint main(){printf(\"hi\");return 0;}]\n"
        "  - writes file to scratch/ directory, no shell escaping needed\n"
        "[TOOL:cmd gcc -o hello hello.c && hello.exe]\n"
        "  - runs shell command (auto cd scratch first)\n\n"
        "Available:\n");

    for (int i = 0; i < g_tool_count; i++) {
        pos += snprintf(buf + pos, buf_sz - pos,
            "- **%s**: %s\n", g_tools[i].name, g_tools[i].description);
    }

    pos += snprintf(buf + pos, buf_sz - pos,
        "\nFor greetings, respond in plain text without tools.\n");
    return pos;
}

int tool_parse_call(const char *text, char *name, int name_sz,
                     char *args, int args_sz) {
    const char *tag = strstr(text, "[TOOL:");
    if (!tag) return 0;
    tag += 6;
    const char *end = strchr(tag, ']');
    if (!end) return 0;

    const char *space = strchr(tag, ' ');
    const char *name_end = (space && space < end) ? space : end;
    int nlen = (int)(name_end - tag);
    if (nlen >= name_sz) nlen = name_sz - 1;
    memcpy(name, tag, nlen);
    name[nlen] = '\0';

    if (space && space < end) {
        const char *arg_start = space + 1;
        while (*arg_start == ' ') arg_start++;
        int alen = (int)(end - arg_start);
        if (alen >= args_sz) alen = args_sz - 1;
        memcpy(args, arg_start, alen);
        args[alen] = '\0';
    } else {
        args[0] = '\0';
    }
    return 1;
}
