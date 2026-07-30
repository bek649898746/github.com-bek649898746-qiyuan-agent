/*
 * mcp_server.c — MCP JSON-RPC 2.0 服务器 v7
 * stdin/stdout 协议，完整 tools/list + tools/call + Token认证
 * seed=828 | 分阶段方案 Phase 6
 */
#include "qiyuan_agent.h"

#define MCP_MAX_LINE 65536
#define MCP_MAX_TOOLS 32

/* ─── 认证状态 ─── */
static char g_mcp_secret[256] = {0};
static int  g_mcp_auth_required = 0;

/* ─── MCP 工具定义 ─── */
typedef struct {
    const char *name;
    const char *description;
    const char *inputSchema; /* JSON string */
} MCPTool;

static MCPTool g_mcp_tools[MCP_MAX_TOOLS];
static int g_mcp_tool_count = 0;

void mcp_register_tool(const char *name, const char *desc, const char *schema) {
    if (g_mcp_tool_count >= MCP_MAX_TOOLS) return;
    g_mcp_tools[g_mcp_tool_count].name        = name;
    g_mcp_tools[g_mcp_tool_count].description = desc;
    g_mcp_tools[g_mcp_tool_count].inputSchema = schema;
    g_mcp_tool_count++;
}

/* ─── 提取 JSON 字段值 (不引用) ─── */
static const char* json_get_str(const char *json, const char *key, char *out, int sz) {
    char search[128];
    snprintf(search, sizeof(search), "\"%s\":\"", key);
    const char *p = strstr(json, search);
    if (!p) return NULL;
    p += strlen(search);
    int i = 0;
    while (*p && *p != '"' && i < sz - 1) {
        if (*p == '\\' && *(p+1)) { p++; out[i++] = *p; }
        else { out[i++] = *p; }
        p++;
    }
    out[i] = '\0';
    return out;
}

static int json_get_int(const char *json, const char *key, int *val) {
    char search[64];
    snprintf(search, sizeof(search), "\"%s\":", key);
    const char *p = strstr(json, search);
    if (!p) return 0;
    p += strlen(search);
    *val = atoi(p);
    return 1;
}

/* ─── 构建 MCP 响应 ─── */
static int mcp_response(const char *id, const char *result, char *out, int sz) {
    if (result) {
        return snprintf(out, sz,
            "{\"jsonrpc\":\"2.0\",\"id\":%s,\"result\":%s}\n", id, result);
    }
    return snprintf(out, sz,
        "{\"jsonrpc\":\"2.0\",\"id\":%s,\"result\":{}}\n", id);
}

static int mcp_error(const char *id, int code, const char *msg, char *out, int sz) {
    char id_str[32];
    if (!id || id[0] == '\0') strcpy(id_str, "null");
    else { memcpy(id_str, id, 31); id_str[31] = '\0'; }

    return snprintf(out, sz,
        "{\"jsonrpc\":\"2.0\",\"id\":%s,\"error\":"
        "{\"code\":%d,\"message\":\"%s\"}}\n",
        id_str, code, msg);
}

/* ─── tools/list 响应 ─── */
static int mcp_tools_list(char *out, int sz) {
    int pos = 0;
    pos += snprintf(out + pos, sz - pos, "{\"tools\":[");

    for (int i = 0; i < g_mcp_tool_count; i++) {
        MCPTool *t = &g_mcp_tools[i];
        pos += snprintf(out + pos, sz - pos,
            "%s{\"name\":\"%s\",\"description\":\"%s\","
            "\"inputSchema\":%s}",
            i > 0 ? "," : "",
            t->name, t->description, t->inputSchema);
    }
    pos += snprintf(out + pos, sz - pos, "]}");
    return pos;
}

/* ─── 初始化响应 ─── */
static int mcp_initialize(const char *id, char *out, int sz) {
    char result_body[4096];
    snprintf(result_body, sizeof(result_body),
        "{\"protocolVersion\":\"2024-11-05\","
        "\"serverInfo\":{\"name\":\"qiyuan-agent\",\"version\":\"%s\"},"
        "\"capabilities\":{\"tools\":{\"listChanged\":true}}}",
        AGENT_VERSION);
    return mcp_response(id, result_body, out, sz);
}

/* ─── 工具调用 ─── */
static int mcp_tools_call(const char *json, const char *id, char *out, int sz) {
    char name[64] = {0};
    char args_str[512] = {0};

    /* 解析 params.name */
    const char *np = strstr(json, "\"name\":\"");
    if (np) {
        np += 8;
        int i = 0;
        while (*np && *np != '"' && i < 63) name[i++] = *np++;
    }

    /* 解析 params.arguments (可能是嵌套 JSON) */
    const char *ap = strstr(json, "\"arguments\":");
    if (ap) {
        ap += 12;
        while (*ap == ' ' || *ap == '\"') ap++;
        int i = 0;
        while (*ap && *ap != '"' && *ap != '}' && i < 511) args_str[i++] = *ap++;
        args_str[i] = '\0';
    }

    if (!name[0]) {
        return mcp_error(id, -32602, "Missing tool name", out, sz);
    }

    /* 执行工具 */
    char result[8192] = {0};
    int rc = tool_execute(name, args_str[0] ? args_str : "--test",
                           result, sizeof(result), 15000);

    /* 转义 result 为 JSON 安全 */
    char safe_result[16384];
    int pos = 0;
    pos += snprintf(safe_result + pos, sizeof(safe_result) - pos,
        "[{\"type\":\"text\",\"text\":\"");
    for (const char *c = result; *c && pos < (int)sizeof(safe_result) - 8; c++) {
        switch (*c) {
            case '"':  pos += snprintf(safe_result + pos, sizeof(safe_result) - pos, "\\\""); break;
            case '\\': pos += snprintf(safe_result + pos, sizeof(safe_result) - pos, "\\\\"); break;
            case '\n': pos += snprintf(safe_result + pos, sizeof(safe_result) - pos, "\\n");  break;
            case '\r': pos += snprintf(safe_result + pos, sizeof(safe_result) - pos, "\\r");  break;
            case '\t': pos += snprintf(safe_result + pos, sizeof(safe_result) - pos, "\\t");  break;
            default:   safe_result[pos++] = *c; break;
        }
    }
    pos += snprintf(safe_result + pos, sizeof(safe_result) - pos,
        "\",\"exit_code\":%d}]", rc);

    char result_wrapper[32768];
    snprintf(result_wrapper, sizeof(result_wrapper),
        "{\"content\":%s,\"isError\":%s}", safe_result, rc != 0 ? "true" : "false");

    return mcp_response(id, result_wrapper, out, sz);
}

/* ─── 认证检查 ─── */
static int mcp_check_auth(const char *json) {
    if (!g_mcp_auth_required) return 1;

    /* 从 JSON 中提取 "auth" 字段 */
    const char *ap = strstr(json, "\"auth\":\"");
    if (!ap) return 0;
    ap += 8;

    char provided[256];
    int i = 0;
    while (*ap && *ap != '"' && i < 255) provided[i++] = *ap++;
    provided[i] = '\0';

    return (strcmp(provided, g_mcp_secret) == 0) ? 1 : 0;
}

/* ─── 主循环: 读 stdin → 解析 → 返回 ─── */
int mcp_server_run(void) {
    char line[MCP_MAX_LINE];
    char out[MCP_MAX_LINE];

    /* ─── 读取共享密钥 ─── */
    DWORD len = GetEnvironmentVariableA("QIYUAN_MCP_SECRET", g_mcp_secret, 255);
    if (len > 0 && len < 256) {
        g_mcp_auth_required = 1;
        fprintf(stderr, "[MCP] 认证已启用 (QIYUAN_MCP_SECRET)\n");
    } else {
        fprintf(stderr, "[MCP] 警告: QIYUAN_MCP_SECRET 未设置, 无认证模式\n");
        fprintf(stderr, "[MCP] 建议: set QIYUAN_MCP_SECRET=<random-token>\n");
    }

    /* 注册 MCP 工具 */
    mcp_register_tool("crypto", "AES/SHA256/RSA/Schnorr ZKP",
        "{\"type\":\"object\",\"properties\":{\"text\":{\"type\":\"string\"}}}");
    mcp_register_tool("fft",    "Cooley-Tukey FFT, 8点DFT",
        "{\"type\":\"object\",\"properties\":{\"n\":{\"type\":\"integer\"}}}");
    mcp_register_tool("linalg", "QR/SVD/CG 数值线性代数",
        "{\"type\":\"object\",\"properties\":{\"op\":{\"type\":\"string\"}}}");
    mcp_register_tool("cr",     "区间算术计算",
        "{\"type\":\"object\",\"properties\":{\"expr\":{\"type\":\"string\"}}}");
    mcp_register_tool("prover", "数学定理证明",
        "{\"type\":\"object\",\"properties\":{\"stmt\":{\"type\":\"string\"}}}");
    mcp_register_tool("route",  "智能路由，自动选择引擎",
        "{\"type\":\"object\",\"properties\":{\"query\":{\"type\":\"string\"}}}");

    while (fgets(line, sizeof(line), stdin)) {
        line[strcspn(line, "\r\n")] = '\0';
        if (line[0] == '\0') continue;

        /* 提取 id */
        char id[32] = {0};
        json_get_str(line, "id", id, sizeof(id));
        if (id[0] == '\0') {
            int nid = 0;
            if (json_get_int(line, "id", &nid)) {
                snprintf(id, sizeof(id), "%d", nid);
            }
        }

        /* 提取 method */
        char method[64] = {0};
        json_get_str(line, "method", method, sizeof(method));

        /* ─── 认证检查 (除 initialize 外都需要) ─── */
        if (g_mcp_auth_required && strcmp(method, "initialize") != 0) {
            if (!mcp_check_auth(line)) {
                mcp_error(id, -32001, "Authentication required. Include 'auth' in params.", out, sizeof(out));
                fputs(out, stdout);
                fflush(stdout);
                continue;
            }
        }

        if (strcmp(method, "initialize") == 0) {
            mcp_initialize(id, out, sizeof(out));
        } else if (strcmp(method, "tools/list") == 0) {
            char tools_json[16384];
            mcp_tools_list(tools_json, sizeof(tools_json));
            mcp_response(id, tools_json, out, sizeof(out));
        } else if (strcmp(method, "tools/call") == 0) {
            mcp_tools_call(line, id, out, sizeof(out));
        } else if (strcmp(method, "notifications/initialized") == 0) {
            continue; /* 静默 */
        } else {
            mcp_error(id, -32601, "Method not found", out, sizeof(out));
        }

        fputs(out, stdout);
        fflush(stdout);
    }

    return 0;
}
