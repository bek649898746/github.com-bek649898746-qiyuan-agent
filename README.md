[README.md](https://github.com/user-attachments/files/30527105/README.md)
# qiyuan-agent

**119KB zero-dependency C Agent shell. No pip, no npm, no Docker. Double-click to run.**

> 一个119KB的零依赖C语言Agent壳。不装Python，不装Node.js，不装Docker。双击运行。

---

## What

A native C agent shell that replaces on-device AI inference with HTTP + Cloud LLM API.

- **Binary**: 119KB (1,158× smaller than Grok Build's 132MB)
- **Dependencies**: zero (WinHTTP + kernel32, built into Windows)
- **Startup**: <100ms (double-click → ready)
- **API latency**: 20-40ms first byte (SSE streaming)
- **Memory**: ~10MB steady state

## Why

Edge AI has been stuck in the "local inference" paradigm for 8 years: TensorFlow Lite → ONNX Runtime → NPU chips. Hardware costs $200-3000 per node, and quantized models lose 30-50% accuracy.

This project proves that an ultra-thin Agent shell (sub-200KB) + HTTP Cloud API can replace all of that. Hardware drops to $1.50 (ESP32-C3).

## Quick Start

```
# 1. Edit API key
notepad qiyuan_agent.conf

# 2. Run
qiyuan_agent.exe

# 3. Chat
Qiyuan> hello
```

## Build

```
gcc -O2 -Wall -Werror -I . src/*.c -o qiyuan_agent.exe -lwinhttp -lws2_32
```

## Benchmarks

| | qiyuan-agent (C) | Python httpx | Node.js fetch |
|---|---|---|---|
| Binary size | 119KB | venv 80MB+ | node_modules 200MB+ |
| Cold start | <100ms | ~800ms | ~1200ms |
| API delay (first byte) | 20-40ms | 60-90ms | 80-120ms |
| Memory | ~10MB | ~60MB | ~80MB |
| CPU (idle) | 0% | 1-2% | 2-5% |

## Modes

```
qiyuan_agent                       Interactive REPL (chat)
qiyuan_agent -p "question"         One-shot query
qiyuan_agent agent stdio           JSON-RPC MCP server
qiyuan_agent server                TCP server on :8282
qiyuan_agent daemon                Daemon mode (auto-restart)
qiyuan_agent --test                Self-test
```

## Architecture

```
qiyuan_agent.exe (Agent Shell)
  │
  ├── WinHTTP → DeepSeek API → SSE streaming → stdout
  │
  ├── [TOOL:name args] → CreateProcess → bridge.ps1
  │     └── 58+ C engines (crypto/fft/linalg/cr/...)
  │
  ├── 128-ring buffer → JSONL persistence → auto-compaction
  │
  ├── call_log → route_learn.exe → self-learning loop
  │
  └── stdin/stdout JSON-RPC → Grok Build MCP integration
```

## Use Cases

- School solar water heating (ESP32 + temp sensor + relay, $2.5 BOM)
- Medical waste tracking (ESP32 + weight sensor + RFID, $3 BOM)
- Smart irrigation (ESP32 + soil moisture + pump, $2 BOM)

## Paper

See [paper/edge_agent_paper.md](paper/edge_agent_paper.md) for the full proposal:
*Zero-Dependency C Agent Shell for Ultra-Lightweight Edge AI: Replacing On-Device Inference with HTTP+Cloud API*

## License

MIT
