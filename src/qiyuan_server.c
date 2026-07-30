/*
 * qiyuan_server.c — TCP 服务器 v8
 * Winsock :8282, 一行一请求, 非阻塞 + Token认证
 * seed=828 | 分阶段方案 Phase 7
 */
#include "qiyuan_agent.h"

#define SERVER_PORT 8282
#define SERVER_BACKLOG 5
#define AUTH_TIMEOUT_SEC 5

static SOCKET g_listen_sock = INVALID_SOCKET;
static int g_server_running = 0;
static char g_server_token[65] = {0};   /* 32字节 hex token */

/* ─── 生成随机 Token ─── */
static void server_generate_token(void) {
    unsigned char rand_bytes[32];
    HCRYPTPROV hProv = 0;

    if (CryptAcquireContextW(&hProv, NULL, NULL,
                              PROV_RSA_FULL, CRYPT_VERIFYCONTEXT)) {
        CryptGenRandom(hProv, sizeof(rand_bytes), rand_bytes);
        CryptReleaseContext(hProv, 0);
    } else {
        /* fallback: 用 time + pid 混合 */
        DWORD seed = (DWORD)time(NULL) ^ GetCurrentProcessId();
        for (int i = 0; i < 32; i++) {
            seed = seed * 1103515245 + 12345;
            rand_bytes[i] = (unsigned char)(seed >> 16);
        }
    }

    for (int i = 0; i < 32; i++) {
        snprintf(g_server_token + i * 2, 3, "%02x", rand_bytes[i]);
    }
    g_server_token[64] = '\0';
}

/* ─── 写 token 到文件供客户端发现 ─── */
static void server_write_token_file(void) {
    char path[768];
    _snprintf(path, 767, "%s\\memory\\server_token.txt", g_work_root);
    path[767] = '\0';

    CreateDirectoryA("memory", NULL);
    HANDLE h = CreateFileA(path, GENERIC_WRITE, FILE_SHARE_READ, NULL,
                            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD written;
        WriteFile(h, g_server_token, (DWORD)strlen(g_server_token), &written, NULL);
        CloseHandle(h);
    }
}

/* ─── 启动 TCP 服务器 ─── */
int server_start(void) {
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return -1;

    server_generate_token();
    server_write_token_file();

    g_listen_sock = socket(AF_INET, SOCK_STREAM, 0);
    if (g_listen_sock == INVALID_SOCKET) return -2;

    /* 设置非阻塞 */
    u_long mode = 1;
    ioctlsocket(g_listen_sock, FIONBIO, &mode);

    int opt = 1;
    setsockopt(g_listen_sock, SOL_SOCKET, SO_REUSEADDR, (const char *)&opt, sizeof(opt));

    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(SERVER_PORT);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if (bind(g_listen_sock, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        closesocket(g_listen_sock);
        return -3;
    }

    if (listen(g_listen_sock, SERVER_BACKLOG) != 0) {
        closesocket(g_listen_sock);
        return -4;
    }

    g_server_running = 1;
    printf("  [SERVER] TCP :%d 已启动 (token: memory/server_token.txt)\n", SERVER_PORT);
    return 0;
}

/* ─── 接受一个连接并处理 ─── */
static void server_handle_client(SOCKET client) {
    /* 设置读超时 AUTH_TIMEOUT_SEC 秒 */
    int timeout = AUTH_TIMEOUT_SEC * 1000;
    setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, (const char *)&timeout, sizeof(timeout));

    char buf[4096];
    int n = recv(client, buf, sizeof(buf) - 1, 0);
    if (n <= 0) { closesocket(client); return; }
    buf[n] = '\0';

    /* 第一行: AUTH <token> 或 engine args (旧客户端兼容) */
    char *line_end = strchr(buf, '\n');
    if (line_end) *line_end = '\0';

    /* ─── Token 认证 ─── */
    if (strncmp(buf, "AUTH ", 5) == 0) {
        const char *provided_token = buf + 5;
        while (*provided_token == ' ') provided_token++;

        if (strcmp(provided_token, g_server_token) != 0) {
            const char *err = "ERROR: AUTH failed\n";
            send(client, err, (int)strlen(err), 0);
            closesocket(client);
            return;
        }
        /* AUTH 通过 → 继续收下一行 (engine args) */
        n = recv(client, buf, sizeof(buf) - 1, 0);
        if (n <= 0) { closesocket(client); return; }
        buf[n] = '\0';
        line_end = strchr(buf, '\n');
        if (line_end) *line_end = '\0';
    } else {
        /* 未认证 → 拒绝旧协议客户端 (v7以前) */
        const char *err = "ERROR: authentication required. Send 'AUTH <token>' first.\n"
                          "Token file: memory/server_token.txt\n";
        send(client, err, (int)strlen(err), 0);
        closesocket(client);
        return;
    }

    /* 解析: engine args */
    char engine[64] = {0}, args[512] = {0};
    sscanf(buf, "%63s %511[^\r\n]", engine, args);

    if (!engine[0]) {
        const char *err = "ERROR: engine required\n";
        send(client, err, (int)strlen(err), 0);
        closesocket(client);
        return;
    }

    printf("  [SERVER] %s %s\n", engine, args[0] ? args : "");

    char result[8192];
    int rc = tool_execute(engine, args[0] ? args : "--test",
                           result, sizeof(result), 15000);

    /* 发送结果 */
    char header[256];
    int hlen = snprintf(header, sizeof(header), "EXIT: %d\n---\n", rc);
    send(client, header, hlen, 0);
    send(client, result, (int)strlen(result), 0);

    closesocket(client);
}

/* ─── 服务器 Tick: 接受连接 ─── */
int server_tick(void) {
    if (!g_server_running) return 0;

    struct sockaddr_in client_addr;
    int addr_len = sizeof(client_addr);
    SOCKET client = accept(g_listen_sock, (struct sockaddr *)&client_addr, &addr_len);

    if (client != INVALID_SOCKET) {
        server_handle_client(client);
        return 1;
    }

    return 0;
}

/* ─── 停止服务器 ─── */
void server_stop(void) {
    if (g_listen_sock != INVALID_SOCKET) {
        closesocket(g_listen_sock);
        g_listen_sock = INVALID_SOCKET;
    }
    WSACleanup();
    g_server_running = 0;
}
