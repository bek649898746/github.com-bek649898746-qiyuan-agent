/*
 * context_compact.c — 上下文压缩 v3
 * 超过120条 → 截断旧消息保留最近5条
 */
#include "qiyuan_agent.h"

int context_compact(AgentState *s) {
    return session_compact(s);
}
