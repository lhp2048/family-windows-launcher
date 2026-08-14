# AuraLite UI 阶段 3（设置/密码/Alert）Implementation Plan

> **For agentic workers:** Implement task-by-task.

**Goal:** 主线程 AuraLite 对话框替换设置/密码/Alert，去掉旁路线程。

**Architecture:** 嵌套 `MessageLoopForUI::Run`；popup `WidgetWin`；密码用子窗口 EDIT。

---

- [x] `ui/modal_loop.*`
- [x] `ui/alert_box.*`
- [x] `ui/password_prompt.*`
- [x] `ui/settings_window.*`
- [x] `main.cpp` 接线；`ApplyAndSave` 主线程直接 Apply
- [x] vcxproj + Debug|x64 构建
- [ ] 手动：设置解锁 / 应用 / 密码错误 / Alert
