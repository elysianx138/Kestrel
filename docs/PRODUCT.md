# Kestrel — Product Specification & Architecture Contract

> **One-liner**: A local-first, native C++20 personal search engine for Windows that indexes filenames, text content, and offline screenshot OCR into SQLite FTS5 — returning ranked results in `< 5ms` and eliminating manual folder navigation via instant clipboard injection (`CF_HDROP`) and file-dialog path switching.

---

## 1. Problem Statement & Core User Journeys

Kestrel targets three recurring friction points on Windows where File Explorer, Everything, and `ripgrep` fall short:

| # | User Journey | Current Friction | Target Kestrel Flow |
| :--- | :--- | :--- | :--- |
| **J1** | **Recent screenshot lookup** | User takes 2–3 screenshots and wants to share them. Must open Explorer, find the screenshot folder, and visually scan uninformative names (`Screenshot_2026xxxx.png`). | Run `ks pic` (or invoke `Alt+Space` → image mode). Results sort by capture/modification time + Frecency; select and press `Ctrl+Enter` to inject directly at cursor. |
| **J2** | **Forgotten filename / scattered media** | Research screenshots, receipts, and notes are scattered across Desktop, Downloads, and WeChat folders. Everything cannot search text inside images or document bodies. | Background thread extracts text via Windows' built-in offline OCR and indexes timestamps + text. User runs `ks pic "<term>"` or `ks "<term>"` and gets ranked matches in `< 5ms`. |
| **J3** | **Sharing / saving across nested drives** | A file lives on `E:\`, but an app's Open/Save dialog defaults to `C:\`. User must click through nested tree views or drag files across overlapping windows. | Press `Ctrl+Enter` to place the file object (`CF_HDROP`) on the clipboard and paste at the active cursor, **or** jump an active Win32 `#32770` Open/Save dialog straight to the selected path (Quick Switch). |

---

## 2. Quantitative Budgets & SLOs

All implementations must stay within these measurable targets:

| Metric | Target | Measurement Method |
| :--- | :--- | :--- |
| Query latency (p95, warm index, 50k files) | **`< 5 ms`** | GoogleTest / benchmark harness querying real SQLite FTS5 DB |
| Cold CLI invoke → stdout (`ks --json`) | **`< 30 ms`** | `hyperfine` over 20 runs on Windows 11 |
| Idle background CPU (no filesystem changes) | **`~0%`** | Task Manager / ETW sampling over 60s |
| Resident memory (launcher idle) | **`< 15 MB`** | Win32 working set size |
| Bundled external model weights | **`0 MB`** | Uses OS-provided `Windows.Media.Ocr` only |
| Admin / UAC elevation required | **None** | Standard user token for all v0.1–v0.4 workflows |

---

## 3. Core Capabilities & Contracts

### 3.1 Zero-Config Auto-Discovery & Ignore Policy
- **Goal**: Works out of the box with zero manual folder setup.
- **Default Roots**:
  - User profile personal directories (`Desktop`, `Documents`, `Downloads`, `Pictures`, plus detected WeChat/QQ file directories when present).
  - Additional fixed local data drives (`D:\`, `E:\`, etc.), excluding removable/network drives by default.
  - Optional Start Menu `.lnk` entries for instant app launch.
- **System Exclusion Rule (Canonical Path Prefix, Never Naive Basename)**:
  - Exclude OS directories by **resolved absolute path prefix** (`%WINDIR%`, `%ProgramFiles%`, `%ProgramFiles(x86)%`, `%ProgramData%`, `%LOCALAPPDATA%`, `%APPDATA%`).
  - A user-created folder named `AppData` inside `Desktop` **must not** be excluded.
- **Noise Directory Ignore List (Configurable)**:
  - Default ignore patterns (`.git`, `node_modules`, `build`, `out`, `dist`, `__pycache__`, `$RECYCLE.BIN`, `System Volume Information`) loaded from a user-editable config / `.kestrelignore` — never hardcoded irreversibly.

### 3.2 Storage & Multilingual Retrieval (`SQLite FTS5`)
- **Single Local Store**: `index.db` in WAL mode (`PRAGMA journal_mode=WAL;`), UTF-8 strictly enforced internally; UTF-16 (`std::wstring`) conversion happens only at Win32/WinRT API boundaries.
- **Core Schema (Conceptual)**:
  - `files(id, path UNIQUE, filename, ext, size, mtime, ctime, kind, content_hash)`
  - `files_fts` (FTS5 virtual table over bigram/N-gram tokenized `filename`, `content_excerpt`, `ocr_text`)
  - `access_events(file_id, opened_at)` — feeds Frecency decay
  - `co_access_edges(src_id, dst_id, weight, updated_at)` — feeds Co-Access graph boost
- **Tokenization**: Lightweight Unicode N-gram (bigram) tokenizer supporting CJK, Latin, and code symbols (`::`, `_`, `/`) uniformly without external dictionaries.

### 3.3 Asynchronous Offline OCR Pipeline
- **Engine**: Windows 10/11 built-in `Windows.Media.Ocr.OcrEngine` (C++/WinRT).
- **Execution Model**: Strictly runs on a low-priority background worker thread queued by content hash (`content_hash` deduplication prevents re-OCRing renamed/moved copies).
- **Failure Isolation**: Corrupt images, unsupported formats, or missing OCR language packs log a structured warning and skip cleanly without blocking indexing or queries.

### 3.4 Ranking Model (`Frecency + Co-Access`)
Final score combines four deterministic, inspectable terms:
1. **Lexical Match**: exact filename > filename prefix > filename substring > content/OCR hit.
2. **Frecency**: exponential recency decay weighted by open frequency (`score * exp(-Δt / τ)`).
3. **Time Boost (`ks pic` mode)**: when no query term is supplied, sorts strictly by `mtime DESC` with Frecency tie-breaking so just-captured screenshots surface at positions 1–3.
4. **Co-Access Boost**: files frequently opened within the same session window (e.g., 10 min) accumulate symmetric edge weight; querying file `A` boosts linked companion file `B`.

### 3.5 Interaction & OS Integration
- **Unified Core (`kestrel_core`)**: Single C++20 static library powering two thin frontends:
  - **CLI (`kestrel` / `ks`)**: human table output, `--json` structured output (stable schema for scripts & AI agents), and `ks pic [query]`.
  - **Native Zero-UI Bar (`Alt+Space`)**: Win32 / Direct2D borderless command bar (no Electron, no WebView).
- **Actions**:
  - `Enter`: open with default system handler (`ShellExecuteW`).
  - `Ctrl+Enter`: copy real file object (`CF_HDROP`) to clipboard and optionally paste into the previously focused window.
  - **Dialog Quick Switch**: when the foreground window is a standard Windows Open/Save dialog (`#32770`), selecting a file or folder writes the resolved path into the dialog and navigates immediately.
- **Failure Modes to Handle Explicitly**:
  - Elevated target window (UIPI blocks simulated paste into admin windows) → keep file in clipboard and notify user cleanly.
  - Missing/deleted file still in index → prune lazily on open failure and surface a clear message.
  - Custom non-`#32770` file dialogs → degrade gracefully to clipboard path/`CF_HDROP` copy.

---

## 4. Competitive Positioning

| Capability | Explorer | Everything | `ripgrep` | Listary | **Kestrel (`ks`)** |
| :--- | :---: | :---: | :---: | :---: | :---: |
| `< 5ms` indexed lookup | ❌ | ✅ | ❌ *(scans disk)* | ✅ | ✅ |
| Zero-config without UAC service | — | ⚠️ *(service/UAC)* | ❌ | ⚠️ | ✅ |
| CJK/EN fuzzy + content search | ⚠️ | ❌ *(names only)* | ✅ | ❌ | ✅ |
| Built-in offline screenshot OCR (`ks pic`) | ❌ | ❌ | ❌ | ❌ | **✅** |
| Frecency + Co-Access graph ranking | ❌ | ❌ | ❌ | ⚠️ | **✅** |
| `CF_HDROP` attach + dialog Quick Switch | ❌ | ❌ | ❌ | ✅ | **✅** |
| Scriptable `--json` / MCP for AI agents | ❌ | ❌ | ⚠️ *(text only)* | ❌ | **✅** |
| Open-source, native C++20, zero Electron | ❌ | ❌ | ✅ | ❌ | **✅** |

---

## 5. Non-Goals

Explicitly out of scope to keep the codebase small and maintainable:
1. **No raw NTFS MFT parsing** (v0.x): avoids mandatory admin UAC elevation and filesystem edge-case risk.
2. **No full File Explorer replacement**: Kestrel eliminates search/attach/path-switching friction; it does not reimplement tabs, previews, or shell extensions.
3. **No bundled ML/embedding weights**: keeps distribution tiny and offline-first via OS OCR + statistical/graph ranking.
4. **No Electron / WebView desktop runtime**: UI remains pure Win32 / Direct2D.

---

## 6. Phased Milestones & Acceptance Criteria

| Milestone | Scope | Verification Gate |
| :--- | :--- | :--- |
| **v0.1.0 — Core CLI Search** | CMake C++20 + GoogleTest + Windows CI; SQLite FTS5 (WAL + UTF-8 bigram); `ks index <dir>`, `ks search <q> [--limit N] [--json]`; canonical system-path exclusion & configurable ignore list. | Tests pass for EN/CJK substring match, empty query, noise ignore, and `Desktop\AppData` non-exclusion; query p95 `< 5ms` on fixture DB. |
| **v0.2.0 — Auto-Discovery & `ks pic` OCR** | Zero-config root discovery; `ReadDirectoryChangesW` incremental watcher; background `Windows.Media.Ocr` worker; `ks pic [query]`. | Adding a test screenshot surfaces via `ks pic` and `ks pic "<ocr text>"` without manual re-index; no query blocking during OCR. |
| **v0.3.0 — Ranking & Clipboard Inject** | `access_events` Frecency decay + `co_access_edges` boost; `CF_HDROP` clipboard injection on `Ctrl+Enter`. | Deterministic ranking tests verify Frecency & co-access promotion; `CF_HDROP` pastes cleanly into Explorer/chat input. |
| **v0.4.0 — Zero-UI Bar, Quick Switch & MCP** | `Alt+Space` Win32/Direct2D bar; `#32770` dialog Quick Switch; zero-dependency `stdio` MCP server mode. | Bar idle RAM `< 15MB`, invoke `< 10ms`; `#32770` jumps to target path; MCP tool calls return valid JSON schema. |

---

## 7. Open Product Decisions (To Align Before v0.2+)

- Default `ks` conflict handling if `Alt+Space` collides with PowerToys Run / other launchers (fallback hotkey choice).
- Whether `co_access_edges` weights are visible/explainable in `--json` output (e.g., `score_breakdown`) for debugging ranking quality.
- Exact image extensions and maximum file size threshold queued for background OCR.
