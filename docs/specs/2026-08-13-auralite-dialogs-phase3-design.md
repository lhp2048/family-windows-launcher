# Family Shell：AuraLite 设置/密码/Alert（阶段 3）设计说明

**日期：** 2026-08-13  
**状态：** 已确认（方案 A + 完整）

## 1. 目标

主线程 AuraLite popup 替换设置 / 密码 / Alert；删除旁路线程与 `WaitFiltered` 模态。

## 2. 模态

在已有 `MessageLoopForUI` 上嵌套 `Run(AcceleratorHandler)`；对话框关闭时 `MessageLoop::Quit()` 仅退出内层。

## 3. 模块

| 文件 | API |
|------|-----|
| `ui/modal_loop.*` | `RunModalLoop()` / `QuitModalLoop()` |
| `ui/alert_box.*` | `ShowAlertBox(text, type) -> int` |
| `ui/password_prompt.*` | `ShowPasswordPrompt(title, out) -> bool`（子窗口 `EDIT`+`ES_PASSWORD`） |
| `ui/settings_window.*` | `ShowSettingsWindow(callbacks)` |

## 4. main 接线

- `AlertBox` / `PromptPassword` / `ShowSettings` 转调上述 API  
- 保留 `RequireAuth`、`DialogSession`、`g_dialogOpen`  
- `ApplyAndSave` 始终在主线程直接 `ApplyShellUi`

## 5. 验证

Debug|x64；设置解锁、开关应用、密码错误/取消、Alert、退出确认。
