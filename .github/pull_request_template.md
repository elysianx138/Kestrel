## 合并模式（必选一项：Ship / Show / Ask）

- [ ] **Ship**：低风险小改动（文档、纯测试、微小修复），CI 全绿后可直接合并
- [ ] **Show**：清晰的中等改动，先展示上下文并可合入，欢迎事后异步反馈
- [ ] **Ask**：核心架构、接口契约或高风险改动，**必须**等待显式 Review 批准后再合并

## 关联 Issue

Closes #

## 摘要（一句话说明解决了什么）

-

---

## Context Map（审查导航，防止重复通读整仓）

### 改动文件表
| 文件路径 | 改动类型 | 一句话说明 |
| :--- | :--- | :--- |
| `src/...` | 新增 / 修改 | |
| `tests/...` | 新增 / 修改 | |

### 故意未改项（Out of Scope）
- （例如：未修改 `CMakeLists.txt` / `VERSION` 版本号；未顺手重构其他模块）

### 审查重点（请 Reviewer / AI 重点核对）
- [ ] 边界条件与错误路径：
- [ ] 性能 / 内存 / 线程安全影响：

### 跳过路径（构建产物，审查时无需读取）
- `build/*`
- `out/*`
- `dist/*`

---

## 验证记录（请贴真实命令与结果）

```powershell
# 示例：
# cmake --build build --config Release
# ctest --test-dir build --output-on-failure -C Release
```

## 自查清单

- [ ] 单个 PR 只解决一件事（Atomic PR），未混入无关构建脚本/文案/版本号改动
- [ ] 提交消息遵循 Conventional Commits（`feat:` / `fix:` / `chore:` 等）
- [ ] 新增或修复逻辑已附带单元测试并通过本地验证
