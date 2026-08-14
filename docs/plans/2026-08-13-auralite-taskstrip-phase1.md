# AuraLite UI 阶段 1（任务条）Implementation Plan

> **For agentic workers:** Implement task-by-task. Steps use checkbox (`- [ ]`) syntax.

**Goal:** 用 AuraLite Views 替换 Win32 自绘任务条，同时接入 AuraLite 消息循环与静态库。

**Architecture:** `FamilyShell.App` 链接 `AuraLite.UI`/`Base`；新增 `ui/task_strip.*` 管理 popup `Widget`；`FamilyShell.Core` 不变；应用窗/对话框仍走现有 Win32。

**Tech Stack:** C++11 源码 / MSVC c++14、AuraLite Views、GDI+、现有 Core。

## Global Constraints

- 第三方仅 `3rd-party/AuraLite`
- 定义 `AURALITE_STATIC`、`NOMINMAX`
- Debug|x64 `/MDd` 与 AuraLite 一致
- 阶段 1 不重写 Apps / Settings 对话框

---

### Task 1: 工程接入 AuraLite

- [x] 编译 `3rd-party/AuraLite/library.sln` Debug|x64
- [x] `FamilyShell.App.vcxproj` 增加 include / lib / 依赖 / `AURALITE_STATIC`
- [x] 解决方案可链接通过（可先空调用头文件）

### Task 2: 消息循环切换

- [x] `wWinMain` 使用 `AtExitManager` + `MessageLoop(TYPE_UI)` + `AcceleratorHandler`
- [x] 与现有托盘 / Host 窗口共存
- [x] GDI+ 初始化与 AuraLite `GdiplusInitializer` 协调（避免双重 Startup）

### Task 3: AuraLite 任务条

- [x] 新增 `ui/task_strip.h` / `ui/task_strip.cpp`
- [x] `Widget::CreatePopupWidget` + `TOPMOST` 底栏
- [x] 自定义 `View`：芯片按钮、时钟、电池（行为对齐现实现）
- [x] `EnsureTaskStrip`/`DestroyTaskStrip` 改调该模块

### Task 4: 验证

- [x] Debug|x64 构建成功并运行
- [x] 任务条显示；应用/设置仍打开现有 Win32 UI
