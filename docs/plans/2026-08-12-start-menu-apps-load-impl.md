# Start Menu Apps Load Implementation Plan

> **For agentic workers:** Implement task-by-task. Steps use checkbox syntax.

**Goal:** Apps window「加载」按钮后台扫描开始菜单 `.lnk`，按 path 合并进 `shortcuts`，图标平铺且不卡 UI。

**Architecture:** Core `EnumerateStartMenuShortcuts()`；App 工作线程扫描 + `WM_APPS_SCAN_DONE` 回传；UI 绘制加载态与图标网格。

**Tech Stack:** C++17, Win32, shell32 (`SHGetFolderPath` / `SHGetFileInfo`)

**Spec:** `docs/specs/2026-08-12-start-menu-apps-load-design.md`

## Global Constraints

- 仅按钮触发；合并非替换；深度≤4；最多200项；跳过卸载项；关闭/隐藏时丢弃迟到结果

---

### Task 1: Core enumerator

- [ ] 新增 `include/family_shell/start_menu_enumerator.h` + `src/start_menu_enumerator.cpp`
- [ ] 加入 `FamilyShell.Core` CMakeLists
- [ ] 构建 Core 通过

### Task 2: Apps UI load + merge + icons

- [ ] `main.cpp`：加载命中区、loading 态、线程、`WM_APPS_SCAN_DONE`、合并、`SaveConfig`
- [ ] 图标缓存 + `DrawApps` 平铺（上限约 48）
- [ ] 隐藏窗口时递增 generation 丢弃结果
- [ ] 全量构建 `FamilyShell.App`

### Task 3: 手工验收

- [ ] 加载不卡；图标可点；二次加载合并；扫描中关窗无崩溃
