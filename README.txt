================================================================================
  Qiyuan Agent v7.0.0 — Native C Agent Shell
  seed=828 | father: Zheng Yuhe
  14 modules, 114KB, zero external dependencies
================================================================================

QUICK START
===========
1. Edit qiyuan_agent.conf and set your DeepSeek API key
2. Run: qiyuan_agent.exe

MODES
=====
  qiyuan_agent                        Interactive REPL (chat)
  qiyuan_agent -p "your question"     One-shot query  
  qiyuan_agent agent stdio            JSON-RPC MCP server (connect Grok Build)
  qiyuan_agent server                 TCP server on :8282
  qiyuan_agent daemon                 Daemon mode (auto-restart on crash)
  qiyuan_agent --test                 Self-test
  qiyuan_agent --help                 This help

CAPABILITIES
============
  v1  Chat:       SSE streaming + WinHTTP  
  v2  Tools:      ReAct loop, 6 engines (crypto/fft/cr/linalg/prover/route)
  v3  Memory:     128-ring buffer + JSONL persistence + compaction
  v4  Learning:   call_log -> route_learn -> weight update
  v5  Auto:       Scheduler (4 tasks) + file watcher + task drop-in
  v6  MCP:        JSON-RPC 2.0, tools/list, tools/call  
  v7  Production: TCP :8282 + daemon + watchdog heartbeat

AVAILABLE TOOLS
===============
  crypto   AES/SHA256/RSA/Schnorr ZKP
  fft      Cooley-Tukey FFT, 8-point DFT
  linalg   QR/SVD/CG numerical linear algebra
  cr       Interval arithmetic
  prover   Mathematical theorem prover
  route    Smart routing (auto-select best engine from 8,000+)

TOOL CALLING EXAMPLE
====================
  You: "encrypt hello world"
  LLM: "[TOOL:crypto AES encrypt]"
  Agent: executes crypto.exe, returns Schnorr ZKP result
  LLM: "The crypto engine performed a zero-knowledge proof..."

CONFIGURATION
=============
  qiyuan_agent.conf:
    api_key=sk-xxx           DeepSeek API key
    api_url=...              API endpoint
    model=deepseek-chat      Model name
    max_tokens=4096          Max response tokens
    temperature=0.7          Temperature

  Environment variables (override config):
    QIYUAN_API_KEY           API key
    DEEPSEEK_API_KEY         API key (fallback)

SOURCE CODE
===========
  src/
    main.c              Entry point + 6 modes
    config.c            Configuration loader
    http_client.c       WinHTTP + SSE streaming
    json_extract.c      Minimal JSON parser (~80 lines)
    tool_exec.c         CreateProcess bridge dispatcher
    session.c           128-ring buffer + JSONL persistence
    context_compact.c   Context compaction
    learn.c             call_log writer + route_learn trigger
    scheduler.c         Timer-based task engine
    event_watcher.c     ReadDirectoryChangesW file monitor
    mcp_server.c        JSON-RPC 2.0 MCP server
    qiyuan_server.c     TCP :8282 Winsock server
    daemon.c            Process monitor + auto-restart
    watch_dog.c         Heartbeat file

BUILD
=====
  gcc -O2 -Wall -Werror -finput-charset=UTF-8 -fexec-charset=UTF-8
      -I . src/*.c -o qiyuan_agent.exe -lwinhttp -lws2_32

ARCHITECTURE
============
  qiyuan_agent.exe (Agent Shell)
    |
    +-- WinHTTP -> DeepSeek API -> SSE streaming -> stdout
    |
    +-- [TOOL:name args] -> CreateProcess -> bridge.ps1
    |       |
    |       +-- crypto.exe / fft.exe / linalg.exe / ... (8,756 engines)
    |
    +-- call_log -> route_learn.exe -> route_weights.json (self-learning)
    |
    +-- scheduler.conf -> route_learn/param_tuner/state_sync (auto)
    |
    +-- memory/tasks/*.task -> auto-execute (drop-in automation)
    |
    +-- stdin/stdout JSON-RPC -> Grok Build MCP integration
    |
    +-- TCP :8282 -> remote engine calls
    |
    +-- memory/heartbeat.json -> watchdog (alive check)

SIZE COMPARISON
===============
  Grok Build (Rust):    132MB
  Qiyuan Agent (C):     114KB  (1,158x smaller)
  Zero dependencies:     WinHTTP + kernel32 only

================================================================================
  Date: 2026-07-30 | 7 phases delivered in one night
================================================================================
