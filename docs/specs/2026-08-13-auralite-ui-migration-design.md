# Family Shell：AuraLite UI 迁移设计说明

**日期：** 2026-08-13  
**状态：** 阶段 1–3 已完成

## 1. 目标

用 `3rd-party/AuraLite`（Views）重写 FamilyShell **窗口 UI**，逐步替换 `main.cpp` 中的 Win32 自绘界面；壳控制逻辑仍留在 `FamilyShell.Core`。

## 2. 原则

| 层 | 技术 |
|----|------|
| 壳 / 系统 | `FamilyShell.Core` + 必要 Win32（托盘、电源、桌面净化、扫描） |
| 窗口 UI | AuraLite `view_framework` + GDI+ |
| 配置 | 现有 RapidJSON / `config.json` 不变 |

## 3. 分阶段

1. **任务条**（已完成）
2. **应用列表窗**（已完成）
3. **设置 / 密码 / Alert**（已完成）— 见 `2026-08-13-auralite-dialogs-phase3-design.md`

## 4. 接入方式

- App 链接 `AuraLite.UI.lib` + `AuraLite.Base.lib`
- UI：`ui/task_strip.*`、`apps_window.*`、`alert_box.*`、`password_prompt.*`、`settings_window.*`、`modal_loop.*`
- 消息循环：`MessageLoopForUI`；对话框嵌套 `Run`
- 语言：MSVC `stdcpp14`；源码 C++11 子集

## 5. 非目标

- 不把 Core 改成依赖 AuraLite
- 不做 WinUI / WebView2

## 6. 验证

- `FamilyShell.sln` Debug|x64 通过
- 任务条 / 应用窗 / 设置解锁与应用均可在主线程 AuraLite 下使用
