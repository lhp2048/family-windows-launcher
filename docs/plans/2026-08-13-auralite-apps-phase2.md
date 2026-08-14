# AuraLite UI 阶段 2（应用列表窗）Implementation Plan

> **For agentic workers:** Implement task-by-task. Steps use checkbox (`- [ ]`) syntax.

**Goal:** 用 AuraLite `AppsView` 完整替换 Win32 应用列表窗。

**Architecture:** `ui/apps_window.*` 托管可激活 popup Widget；`main.cpp` 保留扫描/收藏/启动/图标，经回调注入；扫描完成走 Host 消息 + `RefreshAppsWindow`。

**Tech Stack:** C++11 / MSVC c++14、AuraLite Views、现有 Core。

## Global Constraints

- 第三方仅 `3rd-party/AuraLite`
- `AURALITE_STATIC`、`NOMINMAX`
- 行为完整对齐（选项 1）
- 不迁设置/密码

---

### Task 1: 规格与骨架

- [x] 写入阶段 2 design
- [x] 新增 `ui/apps_window.h` API：Show/Hide/Refresh/IsVisible/GetHwnd + callbacks

### Task 2: AppsView 实现

- [x] `WidgetWin` 可激活 popup + 自绘 header/网格/滚动条
- [x] 鼠标：tab/加载/关闭、选中、双击启动、右键菜单、滚轮与拖条
- [x] 键盘：Esc/方向键/Enter/PgUp/PgDn

### Task 3: 接入 main.cpp

- [x] 实现 callbacks；`ShowAppsWindow`/`HideAppsWindow` 转调
- [x] 扫描完成与 `ApplyShellUi` 调用 `RefreshAppsWindow`
- [x] 停止创建 Win32 `FamilyShellApps`；销毁路径清理 AuraLite 窗
- [x] `vcxproj` 加入 `ui/apps_window.cpp`

### Task 4: 验证

- [x] Debug|x64 构建成功
- [ ] 运行：可见 AuraLite 应用窗，主路径可用（需手动点任务条「应用」确认）
