/*
 * config.c — 配置文件读取
 * 优先级: 环境变量 > qiyuan_agent.conf > 默认值
 */
#include "qiyuan_agent.h"

void config_set_defaults(AgentConfig *cfg) {
    memset(cfg, 0, sizeof(AgentConfig));
    wcscpy(cfg->api_url, DEFAULT_API_URL);
    wcscpy(cfg->model, L"deepseek-chat");
    cfg->max_tokens  = 4096;
    cfg->temperature = 0.7;
    cfg->api_key[0]  = L'\0';
}

/* 读取单行 key=value */
static int parse_config_line(const wchar_t *line, AgentConfig *cfg) {
    wchar_t key[64] = {0}, val[512] = {0};
    if (swscanf(line, L"%63[^=]=%511[^\r\n]", key, val) != 2) return 0;

    /* 去首尾空格 */
    wchar_t *v = val;
    while (*v == L' ' || *v == L'\t') v++;

    if (wcscmp(key, L"api_key") == 0 || wcscmp(key, L"API_KEY") == 0) {
        wcsncpy(cfg->api_key, v, 255);
    } else if (wcscmp(key, L"api_url") == 0) {
        wcsncpy(cfg->api_url, v, 511);
    } else if (wcscmp(key, L"model") == 0) {
        wcsncpy(cfg->model, v, 127);
    } else if (wcscmp(key, L"max_tokens") == 0) {
        cfg->max_tokens = _wtoi(v);
    } else if (wcscmp(key, L"temperature") == 0) {
        cfg->temperature = wcstod(v, NULL);
    }
    return 1;
}

int config_load(AgentConfig *cfg) {
    config_set_defaults(cfg);

    /* 1. 读环境变量 */
    wchar_t env_key[256];
    DWORD len = GetEnvironmentVariableW(L"QIYUAN_API_KEY", env_key, 256);
    if (len > 0 && len < 256) wcsncpy(cfg->api_key, env_key, 255);

    len = GetEnvironmentVariableW(L"DEEPSEEK_API_KEY", env_key, 256);
    if (len > 0 && len < 256 && cfg->api_key[0] == L'\0')
        wcsncpy(cfg->api_key, env_key, 255);

    /* 2. 读配置文件 */
    const wchar_t *conf_paths[] = {
        L"qiyuan_agent.conf",
        L"C:\\Users\\Administrator\\Desktop\\grok-build\\qiyuan_agent.conf",
        NULL
    };

    for (int i = 0; conf_paths[i]; i++) {
        HANDLE h = CreateFileW(conf_paths[i], GENERIC_READ, FILE_SHARE_READ,
                               NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (h == INVALID_HANDLE_VALUE) continue;

        char buf[4096];
        DWORD read;
        if (ReadFile(h, buf, sizeof(buf) - 1, &read, NULL) && read > 0) {
            buf[read] = '\0';
            /* UTF-8 → wide */
            int wlen = MultiByteToWideChar(CP_UTF8, 0, buf, read, NULL, 0);
            wchar_t *wbuf = (wchar_t *)malloc((wlen + 1) * sizeof(wchar_t));
            if (wbuf) {
                MultiByteToWideChar(CP_UTF8, 0, buf, read, wbuf, wlen);
                wbuf[wlen] = L'\0';
                wchar_t *cur = wbuf;
                while (*cur) {
                    /* 找行尾 */
                    wchar_t *end = cur;
                    while (*end && *end != L'\r' && *end != L'\n') end++;
                    wchar_t saved = *end;
                    *end = L'\0';
                    parse_config_line(cur, cfg);
                    if (!saved) break;
                    *end = saved;
                    cur = end;
                    while (*cur == L'\r' || *cur == L'\n') cur++;
                }
                free(wbuf);
            }
        }
        CloseHandle(h);
        if (cfg->api_key[0] != L'\0') break;
    }

    return (cfg->api_key[0] != L'\0') ? 0 : -1;
}
