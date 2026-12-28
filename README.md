<div align="center">

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="./docs/assets/banner-dark.svg" />
  <source media="(prefers-color-scheme: light)" srcset="./docs/assets/banner-light.svg" />
  <img alt="Kestrel — Fast, Local-First Search for Windows" src="./docs/assets/banner-light.svg" width="840" />
</picture>

<p>
  <strong>A native C++20 local search engine for Windows — filenames, document text, and offline screenshot OCR in under 5ms.</strong><br />
  <sub>No Electron. No bundled AI models. Just a keyboard launcher (<code>Alt+Space</code>) and a scriptable CLI (<code>ks</code>).</sub>
</p>

<p>
  <img alt="Windows 10/11" src="https://img.shields.io/badge/Windows-10%20%2F%2011%20x64-0078D6?style=flat-square" />
  <img alt="C++20" src="https://img.shields.io/badge/C%2B%2B-20-DC2626?style=flat-square&logo=cplusplus&logoColor=white" />
  <img alt="Local-First" src="https://img.shields.io/badge/Storage-100%25%20Local-0F172A?style=flat-square" />
  <img alt="Zero Electron" src="https://img.shields.io/badge/UI-Native%20Win32-10B981?style=flat-square" />
  <img alt="License MIT" src="https://img.shields.io/badge/License-MIT-64748B?style=flat-square" />
</p>

<p>
  <a href="#why">Why</a> ·
  <a href="#quick-start">Quick Start</a> ·
  <a href="#features">Features</a> ·
  <a href="#cli--json-output">CLI &amp; JSON</a> ·
  <a href="#architecture">Architecture</a> ·
  <a href="#roadmap">Roadmap</a>
</p>

</div>

---

**Kestrel** (`ks`) is a lightweight, local-first search engine for Windows written in C++20.

Instead of clicking through nested folders or trying to remember exact filenames, Kestrel indexes filenames, plain-text documents, and **screenshot text via Windows' built-in offline OCR** into a local `SQLite FTS5` database. Results are ranked by usage frequency, recency, and co-access patterns — returning in **under 5ms**.

---

## Why

- **File Explorer** is slow and forces manual folder organization.
- **Everything** is unbeatable for exact filenames, but misses partial concepts, document contents, and text inside screenshots.
- **`ripgrep`** is great inside a single code repo, but scans disks on the fly and cannot search images or rank by personal usage.

Kestrel fills the gap for everyday Windows files: one tiny native binary that searches filenames, text, and screenshots together, ranks what you actually open at the top, and exposes both a borderless `Alt+Space` launcher and a `--json` CLI.

---

## Quick Start

### Build from Source

Requires Windows 10/11 (x64), MSVC 2022 (`C++20`), and CMake 3.24+.

```powershell
git clone https://github.com/elysianx138/Kestrel.git
cd Kestrel
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release

# Run unit tests
ctest --test-dir build --output-on-failure -C Release
```

### Usage

```powershell
# Search across filenames, text files, and indexed screenshots
ks "invoice 2026" --limit 5

# Machine-readable JSON output for scripts and AI tools
ks "0x80070005" --json --limit 5

# Check watched folders, index size, and background OCR queue
ks status
```

**Keyboard Launcher (`Alt + Space`)**:
- `Alt + Space` — Open borderless search bar
- `↑` / `↓` — Move selection
- `Enter` — Open file with default system app (or jump active Windows Open/Save file dialog to the selected folder)
- `Ctrl + Enter` — Attach / paste selected file or path directly into the focused app cursor
- `Esc` — Close immediately

---

## Features

| Component | Behavior |
| :--- | :--- |
| **Sub-5ms FTS5 Index** | `SQLite FTS5` (WAL mode) with Unicode N-gram tokenization — handles English, CJK, and code symbols (`::`, `_`, `/`) uniformly without external dictionaries. |
| **Zero-Weight Offline OCR** | Uses Windows' native `Windows.Media.Ocr` (C++/WinRT) on a low-priority background thread. No bundled model weights; OCR text is queried through the same `< 5ms` index. |
| **Usage-Aware Ranking** | Combines Frecency (frequency + recency decay) with a lightweight co-access graph so active documents and notes consistently outrank `node_modules` and stale archives. |
| **Incremental File Watcher** | Monitors configured roots via Win32 `ReadDirectoryChangesW` with near-zero idle CPU; no full-disk rescans on restart. |
| **Native Zero-UI + CLI** | One `kestrel_core` C++20 library backs both the native Win32/Direct2D floating bar (`< 15MB` RAM) and the `kestrel` / `ks` CLI. |

---

## CLI & JSON Output

Every query can emit structured JSON for shell pipelines or local AI tools:

```json
{
  "query": "0x80070005",
  "elapsed_ms": 1.6,
  "results": [
    {
      "path": "C:\\Users\\alex\\Pictures\\Screenshots\\build_error_0x80070005.png",
      "score": 0.93,
      "match": "ocr"
    },
    {
      "path": "C:\\Users\\alex\\Documents\\notes\\win32_permissions.md",
      "score": 0.85,
      "match": "content"
    }
  ]
}
```

---

## Architecture

```text
               ┌──────────────────────────┐    ┌──────────────────────────┐
               │   CLI (`kestrel` / `ks`) │    │  Native Bar (Alt+Space)  │
               │     text / --json / MCP  │    │    Win32 / Direct2D      │
               └────────────┬─────────────┘    └────────────┬─────────────┘
                            │                               │
                            └───────────────┬───────────────┘
                                            ▼
                       ┌─────────────────────────────────────────┐
                       │           kestrel_core (C++20)          │
                       │                                         │
                       │  • Query Engine  (<5ms, Unicode N-gram) │
                       │  • Ranker        (Frecency + Co-Access) │
                       │  • Watcher       (ReadDirectoryChangesW)│
                       │  • OCR Worker    (Windows.Media.Ocr)    │
                       └────────────────────┬────────────────────┘
                                            ▼
                       ┌─────────────────────────────────────────┐
                       │     Local SQLite FTS5 (WAL, UTF-8)      │
                       └─────────────────────────────────────────┘
```

```text
.
├── AGENTS.md                     # Repository workflow & engineering standards
├── CMakeLists.txt                # C++20 build config & version source
├── docs/
│   ├── assets/                   # Dual-theme SVG banners (light / dark)
│   └── adr/                      # Architecture Decision Records
├── src/
│   ├── core/                     # Indexer, watcher, WinRT OCR, ranker
│   ├── cli/                      # `kestrel` / `ks` CLI & JSON output
│   └── ui/                       # Native Win32 / Direct2D floating bar
├── tests/                        # GoogleTest unit & latency tests
└── .github/                      # CI workflows, PR & Issue templates
```

---

## Roadmap

- [ ] **v0.1.0** — `kestrel_core` (SQLite FTS5 N-gram, `ReadDirectoryChangesW` watcher, async `Windows.Media.Ocr`), `ks` CLI with `--json`, and GoogleTest suite
- [ ] **v0.2.0** — Frecency + Co-Access ranker, `Alt+Space` Win32/Direct2D native bar, `Ctrl+Enter` instant attach, and Windows Open/Save File Dialog quick-switch
- [ ] **v0.3.0** — Zero-dependency `stdio` MCP mode and `winget` / `Scoop` packages

---

## Contributing

Read [AGENTS.md](./AGENTS.md) before opening an issue or pull request for commit, PR, and review conventions.

---

## License

MIT
