# 任务栏固定应用 Implementation Plan

> **For agentic workers:** Implement task-by-task. Prefer inline execution in this session. Use `scripts/build.ps1` after code changes. Do not git commit unless the user asks.

**Goal:** 应用面板可固定应用到自研任务栏；点击激活已有窗口或启动；多窗口时弹出仅含该应用的窗口选择面板。

**Architecture:** `AppConfig.taskbarPins` 持久化；`task_strip` 在系统三芯片右侧绘制动态图标芯片；`ActivateOrLaunch` 在 main 中枚举匹配 HWND；`window_switcher` 增加按 appId 过滤的展示入口并复用激活逻辑。

**Tech Stack:** C++ Win32, MxUI, FamilyShell.Core JSON config, 现有 apps/switcher/strip。

**Spec:** `docs/superpowers/specs/2026-08-22-taskbar-pin-apps-design.md`

## Global Constraints

- 仅 `taskbarMode == "custom"` 显示固定图标
- `taskbarPins` 与 `favorites` 独立
- 入口：应用面板右键 + 任务栏图标右键；最多 12 个 pin
- 匹配规则：Alt-Tab 候选 + `NormalizeUsageAppId` 路径相等
- 改完代码后执行 `family_win_desktop/scripts/build.ps1`

## File map

| File | Responsibility |
|------|----------------|
| `config.h` / `json_util.cpp` | `taskbarPins` |
| `main.cpp` | pin CRUD、ActivateOrLaunch、回调桥接 |
| `apps_window.*` | 右键固定/取消固定 |
| `task_strip.*` | 动态 pin 芯片、左右键 |
| `window_switcher.*` | 按 appId 过滤面板、导出激活/枚举辅助 |

---

### Task 1: Config — `taskbarPins`

**Files:**
- Modify: `src/FamilyShell.Core/include/family_shell/config.h`
- Modify: `src/FamilyShell.Core/src/json_util.cpp`
- Modify: `src/FamilyShell.Core/tests/test_core.cpp`（若已有 favorites roundtrip，补 pins）

- [ ] **Step 1:** `AppConfig` 增加 `std::vector<ShortcutEntry> taskbarPins;`
- [ ] **Step 2:** Serialize/Parse 数组键 `taskbarPins`（同 `favorites` 字段结构）
- [ ] **Step 3:** 扩展 core 测试：写入一条 pin，roundtrip 后 path/title 一致
- [ ] **Step 4:** `scripts/build.ps1`（或至少编 Core + test）

---

### Task 2: Main — pin helpers + ActivateOrLaunch

**Files:**
- Modify: `src/FamilyShell.App/main.cpp`
- Modify: `src/FamilyShell.App/ui/window_switcher.h` / `.cpp`（抽出可复用 API）

**Produces:**
- `bool IsTaskbarPinned(path)` / `void ToggleTaskbarPin(path, title)`（上限 12，Toast）
- `void ActivateOrLaunch(const ShortcutEntry&)`  
- `std::vector<HWND> EnumWindowsForAppId(const std::string& app_id)`（可放 switcher 或 main）
- `void ActivateHwnd(HWND)` 对 App 可见（从 switcher 匿名命名空间提升或声明在 header）
- `void ShowAppWindowPicker(HWND strip, const RECT& anchor, const std::string& app_id)`

- [ ] **Step 1:** 在 `window_switcher.h` 声明 `ActivateHwnd`、`ShowAppWindowPicker`；实现过滤版 Enum + 复用现有面板 UI
- [ ] **Step 2:** `main.cpp` 实现 pin CRUD 与 `ActivateOrLaunch`（0 启动 / 1 激活 / N picker）
- [ ] **Step 3:** `build.ps1`

---

### Task 3: Apps window — 右键菜单

**Files:**
- Modify: `apps_window.h` / `apps_window.cpp`
- Modify: `main.cpp` `InstallAppsWindowBridge`

- [ ] **Step 1:** Callbacks 增加 `is_taskbar_pinned`、`on_toggle_taskbar_pin`
- [ ] **Step 2:** `ShowContextMenu` 增加「添加到任务栏」/「取消固定」
- [ ] **Step 3:** 桥接 Toggle + `RefreshTaskStrip`（或 Invalidate strip）
- [ ] **Step 4:** `build.ps1`

---

### Task 4: Task strip — 图标芯片

**Files:**
- Modify: `task_strip.h` / `task_strip.cpp`
- Modify: `main.cpp` strip callbacks

- [ ] **Step 1:** Callbacks：`pin_count` / `pin_at` / `icon_for_pin` / `on_pin_click` / `on_pin_context`
- [ ] **Step 2:** 在 `kChipCount` 系统芯片右侧布局并绘制 pin 图标；左键 `on_pin_click`；右键菜单打开/取消固定
- [ ] **Step 3:** pin 变更后刷新 strip
- [ ] **Step 4:** `build.ps1`；手工冒烟清单见下

---

## 冒烟清单

1. 应用面板右键固定 → 任务栏出现图标  
2. 再右键取消固定（面板与任务栏各测一次）  
3. 未运行应用点击 → 启动  
4. 单窗口运行中点击 → 前置  
5. 多窗口（如多记事本）→ 选择面板只列该应用 → 点选激活  
6. 常用与固定互不影响  

## Spec coverage

| Spec | Task |
|------|------|
| taskbarPins 持久化 | 1 |
| 激活或启动 / 多窗 picker | 2 |
| 应用面板右键 | 3 |
| 任务栏图标与右键 | 4 |
| 与常用独立、上限 12 | 1–3 |
| 非目标未纳入 | — |
