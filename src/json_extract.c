/*
 * json_extract.c — 手写JSON提取器
 * 只提取 choices[0].delta.content 字段
 * 零库依赖，~80行
 */
#include "qiyuan_agent.h"

/* 提取 "content":"..." 中的字符串值，处理转义 */
int json_extract_content(const char *json, char *out, int out_sz) {
    const char *key = "\"content\":\"";
    const char *p = strstr(json, key);
    if (!p) {
        /* SSE可能有多层嵌套: "delta":{"content":"..." */
        key = "\"content\": \"";
        p = strstr(json, key);
    }
    if (!p) return 0;

    p += strlen(key);
    int max_scan = 8192;  /* 安全上限：最多扫描 8KB */
    int scanned = 0;
    int i = 0;
    while (*p && i < out_sz - 1 && scanned < max_scan) {
        scanned++;
        if (*p == '\\' && *(p+1)) {
            p++;
            switch (*p) {
                case 'n':  out[i++] = '\n'; break;
                case 't':  out[i++] = '\t'; break;
                case 'r':  out[i++] = '\r'; break;
                case '"':  out[i++] = '"';  break;
                case '\\': out[i++] = '\\'; break;
                case 'u':
                    /* 跳过 unicode 转义 (\\uXXXX) */
                    if (*(p+1) && *(p+2) && *(p+3) && *(p+4)) {
                        unsigned int cp = 0;
                        for (int j = 1; j <= 4; j++) {
                            char c = *(p+j);
                            cp <<= 4;
                            if      (c >= '0' && c <= '9') cp |= (c - '0');
                            else if (c >= 'a' && c <= 'f') cp |= (c - 'a' + 10);
                            else if (c >= 'A' && c <= 'F') cp |= (c - 'A' + 10);
                        }
                        /* 仅输出 ASCII 范围内的字符 */
                        if (cp < 128) out[i++] = (char)cp;
                        else { out[i++] = '?'; }
                        p += 4;
                    }
                    break;
                default:  out[i++] = *p; break;
            }
        } else if (*p == '"') {
            break; /* 字符串结束 */
        } else {
            out[i++] = *p;
        }
        p++;
    }
    out[i] = '\0';
    return i;
}

/* 从 SSE data 行提取 content */
int json_extract_sse(const char *sse_line, char *out, int out_sz) {
    /* SSE 格式: data: {"choices":[{"delta":{"content":"hello"}}]} */
    const char *p = sse_line;
    while (*p == ' ' || *p == '\t') p++;

    int has_data = (strncmp(p, "data:", 5) == 0);
    if (!has_data && *p != '{') return 0;

    if (has_data) p += 5;
    while (*p == ' ') p++;
    if (strncmp(p, "[DONE]", 6) == 0) return -1;

    return json_extract_content(p, out, out_sz);
}
