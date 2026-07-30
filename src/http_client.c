/*
 * http_client.c — WinHTTP POST + SSE 流式解析
 * 零库依赖，Windows原生WinHTTP
 */
#include "qiyuan_agent.h"

/* link: -lwinhttp */

/* ─── 构建 JSON 请求体 ─── */
static int build_request_json(AgentState *s, const char *user_msg,
                               char *out, int out_sz) {
    int pos = 0;
#define APPEND(fmt, ...) do { \
    if (pos < out_sz - 1) { \
        int n = snprintf(out + pos, out_sz - pos, fmt, ##__VA_ARGS__); \
        pos += (n > 0 ? n : 0); \
        if (pos >= out_sz) pos = out_sz - 1; \
    } \
} while(0)
#define BYTE(c) do { if (pos < out_sz - 1) out[pos++] = (c); } while(0)

    APPEND("{\"model\":\"%S\",\"messages\":[", s->cfg.model);

    /* 注入历史 */
    int start = s->history_count > 10 ? s->history_count - 10 : 0;
    int added = 0;
    for (int i = start; i < s->history_count; i++) {
        HistoryEntry *e = &s->history[i];
        APPEND("%s{\"role\":\"%s\",\"content\":\"", added > 0 ? "," : "", e->role);
        for (const char *c = e->content; *c; c++) {
            switch (*c) {
                case '"':  APPEND("\\\""); break;
                case '\\': APPEND("\\\\"); break;
                case '\n': APPEND("\\n");  break;
                case '\r': APPEND("\\r");  break;
                case '\t': APPEND("\\t");  break;
                default:   BYTE(*c); break;
            }
        }
        APPEND("\"}");
        added++;
    }
    if (added == 0) {
        APPEND("{\"role\":\"user\",\"content\":\"hi\"}");
        added = 1;
    }

    APPEND("],\"stream\":true,\"max_tokens\":%d,\"temperature\":%.1f}", s->cfg.max_tokens, s->cfg.temperature);

    /* 诊断: 写出请求体到文件 */
    {
        FILE *diag = fopen("_last_request.json", "wb");
        if (diag) { fwrite(out, 1, pos, diag); fclose(diag); }
    }

    return pos;
}

/* ─── HTTP 响应接收回调 ─── */
typedef struct {
    char  *buf;
    int    size;
    int    pos;
    int    content_started;
} SSEReceiver;

/* ─── SSE 流式读取 ─── */
static int read_sse_stream(HINTERNET hRequest, char *reply, int reply_sz) {
    char buf[4096];
    char partial[4096] = {0}; /* 跨 chunk 的残片 */
    int partial_len = 0;
    int reply_len = 0;
    DWORD avail, read;

    DWORD sse_start = GetTickCount();
    while (reply_len < reply_sz - 1) {
        /* 总超时 120 秒 */
        if (GetTickCount() - sse_start > 120000) {
            reply[reply_len] = '\0';
            return reply_len;
        }
        /* 检查可用数据 */
        if (!WinHttpQueryDataAvailable(hRequest, &avail)) break;
        if (avail == 0) { Sleep(50); continue; }

        DWORD to_read = avail < sizeof(buf) - 1 ? avail : sizeof(buf) - 1;
        if (!WinHttpReadData(hRequest, buf, to_read, &read)) break;
        if (read == 0) break;
        buf[read] = '\0';

        /* 拼接残片 */
        char *chunk = buf;
        int chunk_len = (int)read;

        if (partial_len > 0) {
            int copy = chunk_len;
            if (partial_len + copy >= (int)sizeof(partial)) copy = sizeof(partial) - partial_len - 1;
            memcpy(partial + partial_len, chunk, copy);
            partial_len += copy;
            partial[partial_len] = '\0';
            chunk = partial;
            chunk_len = partial_len;
            partial_len = 0;
        }

        /* 按行解析 SSE */
        char *line_start = chunk;
        for (int i = 0; i <= chunk_len; i++) {
            if (chunk[i] == '\n' || chunk[i] == '\0') {
                chunk[i] = '\0';
                if (line_start < chunk + i) {
                    char content[4096];
                    int r = json_extract_sse(line_start, content, sizeof(content));
                    if (r > 0) {
                        /* UTF-8 清洗: 过滤非法字节 */
                        int clean_len = 0;
                        const unsigned char *cp = (const unsigned char *)content;
                        const unsigned char *ce = cp + r;
                        while (cp < ce) {
                            if (*cp < 0x80) { cp++; clean_len++; }
                            else if ((*cp & 0xE0) == 0xC0 && cp+1 < ce && (*(cp+1) & 0xC0) == 0x80) { cp += 2; clean_len += 2; }
                            else if ((*cp & 0xF0) == 0xE0 && cp+2 < ce && (*(cp+1) & 0xC0) == 0x80 && (*(cp+2) & 0xC0) == 0x80) { cp += 3; clean_len += 3; }
                            else if ((*cp & 0xF8) == 0xF0 && cp+3 < ce && (*(cp+1) & 0xC0) == 0x80 && (*(cp+2) & 0xC0) == 0x80 && (*(cp+3) & 0xC0) == 0x80) { cp += 4; clean_len += 4; }
                            else { cp++; } /* skip invalid */
                        }
                        int remain = reply_sz - reply_len - 1;
                        int copy = clean_len < remain ? clean_len : remain;
                        /* 用清洗后的内容 */
                        cp = (const unsigned char *)content;
                        while (copy > 0) {
                            reply[reply_len++] = (char)*cp++;
                            copy--;
                        }
                        const unsigned char *cp2 = (const unsigned char *)content;
                        int fw = (int)fwrite(cp2, 1, clean_len, stdout);
                        if (fw > 0) fflush(stdout);
                    } else if (r == -1) {
                        /* [DONE] — 流结束 */
                        reply[reply_len] = '\0';
                        return reply_len;
                    }
                }
                line_start = chunk + i + 1;
            }
        }

        /* 未完成的行 → 保存为残片 */
        if (line_start < chunk + chunk_len) {
            partial_len = (int)(chunk + chunk_len - line_start);
            if (partial_len < (int)sizeof(partial)) {
                memcpy(partial, line_start, partial_len);
                partial[partial_len] = '\0';
            } else {
                partial_len = 0;
            }
        }
    }

    reply[reply_len] = '\0';
    return reply_len;
}

/* ─── 公共接口: 初始化 HTTP 会话 ─── */
int http_init(AgentState *s) {
    s->hSession = WinHttpOpen(L"QiyuanAgent/1.0",
                               WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                               WINHTTP_NO_PROXY_NAME,
                               WINHTTP_NO_PROXY_BYPASS, 0);
    if (!s->hSession) {
        fprintf(stderr, "[ERR] WinHttpOpen failed: %lu\n", GetLastError());
        return -1;
    }

    /* 设置超时 */
    WinHttpSetTimeouts(s->hSession, 10000, 10000, 30000, 30000);
    return 0;
}

void http_cleanup(AgentState *s) {
    if (s->hSession) {
        WinHttpCloseHandle(s->hSession);
        s->hSession = NULL;
    }
}

/* ─── 公共接口: 发起对话 ─── */
int http_chat(AgentState *s, const char *user_msg, char *reply, int reply_sz) {
    if (!s->hSession) {
        if (http_init(s) != 0) return -1;
    }

    int is_local = (wcsstr(s->cfg.api_url, L"http://") != NULL);

    /* 1. 解析 URL */
    URL_COMPONENTS urlComp = {0};
    urlComp.dwStructSize = sizeof(urlComp);
    wchar_t host[256], path[1024];
    urlComp.lpszHostName  = host;
    urlComp.dwHostNameLength = 256;
    urlComp.lpszUrlPath   = path;
    urlComp.dwUrlPathLength  = 1024;

    if (!WinHttpCrackUrl(s->cfg.api_url, 0, 0, &urlComp)) {
        fprintf(stderr, "[ERR] Bad URL: %S\n", s->cfg.api_url);
        return -2;
    }

    /* 2. 连接 */
    HINTERNET hConnect = WinHttpConnect(s->hSession, host,
                                         urlComp.nPort ? urlComp.nPort : (is_local ? 80 : 443), 0);
    if (!hConnect) {
        fprintf(stderr, "[ERR] Connect failed: %lu\n", GetLastError());
        return -3;
    }

    /* 3. 打开请求 — 本地HTTP不加SSL */
    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"POST", path,
                                             NULL, WINHTTP_NO_REFERER,
                                             WINHTTP_DEFAULT_ACCEPT_TYPES,
                                             is_local ? 0 : WINHTTP_FLAG_SECURE);
    if (!hRequest) {
        fprintf(stderr, "[ERR] OpenRequest failed: %lu\n", GetLastError());
        WinHttpCloseHandle(hConnect);
        return -4;
    }

    /* 4. 构造 JSON 请求体 */
    char *json_body = (char *)malloc(MAX_BUF);
    if (!json_body) {
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        return -5;
    }
    int body_len = build_request_json(s, user_msg, json_body, MAX_BUF);

    /* 5. 设置请求头 */
    wchar_t headers[512];
    int hlen = _snwprintf(headers, 512,
        L"Content-Type: application/json\r\n"
        L"Authorization: Bearer %s\r\n"
        L"Accept: text/event-stream\r\n",
        s->cfg.api_key);

    if (!WinHttpSendRequest(hRequest, headers, hlen,
                             json_body, body_len, body_len, 0)) {
        fprintf(stderr, "[ERR] SendRequest failed: %lu\n", GetLastError());
        free(json_body);
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        return -6;
    }

    /* 6. 接收响应 */
    if (!WinHttpReceiveResponse(hRequest, NULL)) {
        fprintf(stderr, "[ERR] ReceiveResponse failed: %lu\n", GetLastError());
        free(json_body);
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        return -7;
    }

    /* 7. 检查 HTTP 状态码 */
    DWORD status = 0, status_size = sizeof(status);
    WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                         WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_size, WINHTTP_NO_HEADER_INDEX);
    if (status != 200) {
        fprintf(stderr, "[ERR] HTTP %lu\n", status);
        /* 读取错误消息 */
        char err_buf[2048];
        DWORD read;
        WinHttpReadData(hRequest, err_buf, sizeof(err_buf) - 1, &read);
        err_buf[read] = '\0';
        fprintf(stderr, "[ERR] %s\n", err_buf);
        free(json_body);
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        return -(int)status;
    }

    /* 8. 流式读取 SSE */
    int reply_len = read_sse_stream(hRequest, reply, reply_sz);
    s->api_calls++;

    free(json_body);
    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);

    if (reply_len < 0) return -8;
    return reply_len;
}
