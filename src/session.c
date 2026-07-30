/*
 * session.c — 会话管理 v8
 * 128条环形缓冲区 + JSONL持久化 (原子替换) + 压缩触发
 */
#include "qiyuan_agent.h"

int session_save(AgentState *s) {
    char file_path[768], tmp_path[768], mem_path[768];
    _snprintf(mem_path, 767, "%s\\memory", g_work_root); mem_path[767] = '\0';
    _snprintf(file_path, 767, "%s\\session_history.jsonl", mem_path); file_path[767] = '\0';
    _snprintf(tmp_path, 767, "%s\\session_history.tmp", mem_path); tmp_path[767] = '\0';

    CreateDirectoryA(mem_path, NULL);

    /* Atomic: write .tmp, then rename */
    HANDLE h = CreateFileA(tmp_path, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return -1;

    for (int i = 0; i < s->history_count; i++) {
        HistoryEntry *e = &s->history[i];
        char line[4608];
        int len = 0;
        len += snprintf(line + len, sizeof(line) - len,
                        "{\"role\":\"%s\",\"content\":\"", e->role);
        for (const char *c = e->content; *c && len < (int)sizeof(line) - 4; c++) {
            switch (*c) {
                case '"':  len += snprintf(line + len, sizeof(line) - len, "\\\""); break;
                case '\\': len += snprintf(line + len, sizeof(line) - len, "\\\\"); break;
                case '\n': len += snprintf(line + len, sizeof(line) - len, "\\n");  break;
                case '\r': len += snprintf(line + len, sizeof(line) - len, "\\r");  break;
                case '\t': len += snprintf(line + len, sizeof(line) - len, "\\t");  break;
                default:   line[len++] = *c; break;
            }
        }
        len += snprintf(line + len, sizeof(line) - len, "\"}\r\n");
        DWORD written;
        WriteFile(h, line, len, &written, NULL);
    }
    CloseHandle(h);

    /* Atomic rename: delete old, move tmp to final */
    DeleteFileA(file_path);
    MoveFileA(tmp_path, file_path);
    return 0;
}

int session_load(AgentState *s) {
    char file_path[768];
    _snprintf(file_path, 767, "%s\\memory\\session_history.jsonl", g_work_root);
    file_path[767] = '\0';
    HANDLE h = CreateFileA(file_path, GENERIC_READ, FILE_SHARE_READ, NULL,
                            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return -1;

    char buf[65536];
    DWORD total;
    if (!ReadFile(h, buf, sizeof(buf) - 1, &total, NULL) || total == 0) {
        CloseHandle(h);
        return -2;
    }
    buf[total] = '\0';
    CloseHandle(h);

    s->history_count = 0;
    char *line_start = buf;
    for (char *p = buf; *p && s->history_count < MAX_HISTORY; p++) {
        if (*p == '\n' || *p == '\0') {
            *p = '\0';
            if (line_start < p && *line_start == '{') {
                HistoryEntry *e = &s->history[s->history_count];

                const char *rp = strstr(line_start, "\"role\":\"");
                if (rp) { rp += 8; int i = 0; while (*rp && *rp != '"' && i < 15) e->role[i++] = *rp++; e->role[i] = '\0'; }
                else { strcpy(e->role, "user"); }

                const char *cp = strstr(line_start, "\"content\":");
                if (cp) {
                    cp = strchr(cp + 9, '"'); if (cp) cp++;
                    if (cp) {
                        int i = 0;
                        while (*cp && i < 4095) {
                            if (*cp == '\\' && *(cp+1)) { cp++; switch (*cp) { case 'n': e->content[i++]='\n'; break; case 't': e->content[i++]='\t'; break; case '"': e->content[i++]='"'; break; case '\\': e->content[i++]='\\'; break; case 'r': e->content[i++]='\r'; break; default: e->content[i++]=*cp; } }
                            else if (*cp == '"') break;
                            else e->content[i++] = *cp;
                            cp++;
                        }
                        e->content[i] = '\0';
                    }
                }
                if (e->role[0] && e->content[0]) s->history_count++;
            }
            line_start = p + 1;
        }
    }
    return s->history_count;
}

int session_compact(AgentState *s) {
    if (s->history_count < 120) return 0;
    int keep = 5;
    int start = s->history_count - keep;
    memmove(&s->history[1], &s->history[start], keep * sizeof(HistoryEntry));
    HistoryEntry *h = &s->history[0];
    strcpy(h->role, "system");
    snprintf(h->content, sizeof(h->content), "[Compacted] context trimmed to %d messages", keep + 1);
    s->history_count = keep + 1;
    return 1;
}
