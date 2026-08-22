# FamilyShell.App

Win32 + **MxUI** 宿主：全屏启动台、自研底栏、应用面板、设置、管控蒙版等。业务逻辑与配置在 `FamilyShell.Core`。

HTML 原型：`../../prototype/`（`index.html`、`calendar.html`）。

## 构建

VS 2022 打开 `../FamilyShell.sln`，**Debug|x64** / **Release|x64**。

```powershell
..\..\scripts\build.ps1
```

输出：`../build/x64/Debug/FamilyShell.App.exe`（或 `x64/Release`）。

## 模块（`ui/`）

| 文件 | 职责 |
|------|------|
| `task_strip.*` | 自研任务条：芯片、固定图标（拖排序）、时钟 hover、日历入口 |
| `calendar_popup.*` | 月历弹层（公历 + 农历/节气） |
| `lunar_util.*` | 农历 / 节气 / 格子短文案 |
| `apps_window.*` | 应用面板（常用/系统/自定义网格） |
| `add_app_dialog.*` | 添加/编辑自定义应用 |
| `settings_window.*` | 设置常规/高级；关闭应用 |
| `window_switcher.*` | 窗口切换；按路径/包名/AUMID 枚举应用窗口 |
| `shell_popup_menu.*` | 暗色右键菜单 |
| `app_usage_window.*` / `usage_overlay.*` | 应用管控与蒙版 |
| `password_prompt.*` / `alert_box.*` / `app_toast.*` | 密码、确认、Toast |

宿主编排、固定激活、WindowsApps 启动：`main.cpp`。

## 功能说明

见仓库根目录 [docs/CURRENT.md](../../docs/CURRENT.md)。
