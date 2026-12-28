# AGENTS.md — Kestrel Repository Contract & Engineering Workflow

本文件是 **Kestrel**（CLI: `kestrel` / `ks`）面向所有 AI Agent 与人类开发者的**最高工程行为宪法**。任何改动、提单、开 PR 或 Code Review 均须严格遵守以下约定。

---

## 1. 项目定位与技术约束

- **定位**：Windows 10/11 原生 C++20 极速本地搜索引擎（`Local-Fast` · `Zero-UI` · `AI-Ready`）。
- **核心原则**：
  - 查询延迟红线：`< 5ms`（只读本地索引，严禁在查询路径全盘遍历或同步跑 OCR）。
  - 零 Electron、零重型运行环境、零外置大模型权重依赖（OCR 使用 Windows 原生离线 `Windows.Media.Ocr`）。
  - 所有内部字符串与 SQLite FTS5 存储统一使用 **UTF-8**，仅在 Win32 / WinRT API 边界显式转换为 UTF-16（`std::wstring`）。
- **禁止修改 / 忽略扫描路径**：`build/*`、`out/*`、`dist/*`（构建产物严禁提交，审查与检索时默认跳过）。

---

## 2. 常用构建与验证命令（CMake + CTest）

> 所有功能与修复 PR 合并前，必须实测以下构建与测试命令并附真实输出（未跑过的测试严禁声称通过）：

```powershell
# 配置与构建（Debug / Release）
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release

# 运行全部单元测试
ctest --test-dir build --output-on-failure -C Release
```

---

## 3. Git / PR / Issue / Review 五大协作契约

- **Atomic PR 与短分支**：一个分支、一个 PR 只解决一件事并附带测试；多层大需求拆为 Stacked PRs，禁止把部署脚本、新平台适配和文案调整混进同一个 PR。
- **Conventional Commits 与 SemVer**：提交消息用 `feat:` / `fix:` / `chore:` / `perf:` / `test:` / `refactor:` / `docs:` / `ci:` 等前缀；功能分支**禁止**顺手修改 `CMakeLists.txt`、`VERSION` 等版本源版本号，发版统一由独立的 Release PR/commit 同步更新所有版本源（含 CLI `--version` 与 UI 角标）。
- **PR 描述契约**：开 PR 必须按 `.github/pull_request_template.md` 填写，顶部勾选 **Ship / Show / Ask**，给出 **Context Map**（改动文件表、故意未改项、审查重点），并注明跳过 `build/*`、`out/*`、`dist/*` 等构建产物以免 AI 重复通读。
- **Issue 提单契约**：用 `gh issue create` 或网页提缺陷时，必须按 `.github/ISSUE_TEMPLATE/bug.md` 分节写（级别与关联 / 定位与根因 / 影响 / 复现 / 验收标准），禁止糊成单段纯文字，验收标准统一用 `- [ ]` 列表。
- **Actionable Review（抓大放小）**：审查使用 **Conventional Comments**（区分 `issue (blocking)`、`suggestion (non-blocking)`、`nitpick`），仅对 `blocking` 与高危契约卡门禁，不扣风格细节；每条需修复的发现必须附精确 `file:line` 锚点、根因与验收标准，让修复方无需重读整仓即可定位。

---

## 4. 任务粒度与测试优先准则

1. **Test-First Loop**：修复 Bug 或新增核心查询/索引能力时，优先补齐复现用例或边界测试（空串、中文/多语言子串、特殊符号、并发/句柄异常），确认失败后再实现直至全绿。
2. **小步提交**：单个 PR 有效代码改动尽量控制在 300–400 行以内，超出时主动拆分为 Stacked PRs。
3. **不擅自改范围**：严禁在修 Bug 时顺手重构无关模块、修改版本号或格式化未改动的文件。
