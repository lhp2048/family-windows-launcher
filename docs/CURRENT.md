# Family Shell — 功能现状（2026-08-22）

本文描述 **当前可运行版本** 的产品能力与关键实现入口，便于接手与验收。细节设计见 `docs/superpowers/specs/`。

## 产品定位

Windows 桌面壳 / 启动台：自研底栏任务条 + 应用面板 + 设置 + 应用时长管控。普通模式可保留 explorer；高级设置可切换系统/自研任务栏。

## 功能一览

### 任务条（自研）

| 能力 | 说明 |
|------|------|
| 系统芯片 | 设置 → 应用 → 窗口（左起） |
| 固定应用 | `taskbarPins`，与常用独立；右键添加/取消；上限 12 |
| 固定拖动排序 | 仅固定图标可拖；幽灵图标 + 插入线；写入配置 |
| 激活或启动 | 有窗口则激活；多窗口弹出筛选切换器；无则启动 |
| WindowsApps | 商店/打包应用用 AUMID 启动；窗口按包家族名/AUMID 关联 |
| 时钟 / 农历 | 右下角时间+日期+农历/节气；hover 高亮 |
| 日历弹层 | 点击时钟弹出月历（公历+农历/节气），贴工作区右侧 |
| 电量 | 时钟右侧电池指示 |
| 右键菜单 | 终端、应用中心、资源管理器、任务管理器、应用管控、设置等 |

### 应用面板

| Tab | 数据 |
|-----|------|
| 常用 | `favorites` |
| 系统 | 开始菜单扫描 `shortcuts` |
| 自定义 | 手添 `customApps`（添加/编辑/删除对话框） |

- 图标网格：**固定单元格宽度**，少图标时不拉满整行  
- 右键：打开、常用、任务栏固定；自定义项另有编辑/删除  
- 原型：`prototype/index.html`、`prototype/calendar.html`

### 设置

| Tab | 内容 |
|-----|------|
| 常规（免密） | 开机自启、隐藏桌面图标、黑色壁纸、禁用桌面右键 |
| 高级（验密） | 退出恢复桌面、任务栏系统/自研、恢复桌面、添加快捷方式 |

底部：`应用` | `关闭` | `关闭应用`  
- **关闭应用**：未解锁高级则先验密；本会话已进高级则免密，再确认退出  

### 应用管控

策略 + 应用绑定 + 日用量；超限蒙版与加时（密码）。入口：任务条右键「应用管控」。

### 其它

- 管理密码（首次设置）；托盘恢复桌面 / 退出需密码  
- MxUI 暗色主题；Shell 弹层菜单、窗口切换器、Toast  

## 配置（摘要）

路径：`%AppData%\FamilyShell\`（含 `config.json` 等）

| 键 | 含义 |
|----|------|
| `favorites` | 常用 |
| `taskbarPins` | 任务栏固定（有序） |
| `customApps` | 自定义应用 |
| `shortcuts` | 系统扫描缓存 |
| `usage` | 管控策略与用量 |
| `taskbarMode` | `system` / `custom` 等 |

## 主要源码

| 模块 | 路径 |
|------|------|
| 宿主 / 启动 / 固定 / 商店启动 | `src/FamilyShell.App/main.cpp` |
| 任务条 | `ui/task_strip.*` |
| 日历 | `ui/calendar_popup.*` |
| 农历 | `ui/lunar_util.*` |
| 应用面板 | `ui/apps_window.*` |
| 添加应用对话框 | `ui/add_app_dialog.*` |
| 设置 | `ui/settings_window.*` |
| 窗口切换 | `ui/window_switcher.*` |
| 管控 UI / 蒙版 | `ui/app_usage_window.*`、`ui/usage_overlay.*` |
| 配置与桌面控制 | `src/FamilyShell.Core/` |

## 构建

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\build.ps1
```

输出：`src/build/x64/Debug/FamilyShell.App.exe`（需 VS 2022 + MxUI 已编）

改 MxUI 源码时先编 `3rd-party/MxUI`，再跑 `build.ps1`。

## 设计 / 计划索引（近期）

| 主题 | Spec |
|------|------|
| 任务栏固定 | [2026-08-22-taskbar-pin-apps-design.md](superpowers/specs/2026-08-22-taskbar-pin-apps-design.md) |
| 自定义应用 | [2026-08-22-custom-apps-design.md](superpowers/specs/2026-08-22-custom-apps-design.md) |
| 设置 Tab | [2026-08-22-settings-tabs-design.md](superpowers/specs/2026-08-22-settings-tabs-design.md) |
| 日历弹层 | [2026-08-22-calendar-popup-design.md](superpowers/specs/2026-08-22-calendar-popup-design.md) |
| 窗口切换器 | [2026-08-21-window-switcher-panel-design.md](superpowers/specs/2026-08-21-window-switcher-panel-design.md) |
| 应用管控 | [2026-08-21-app-usage-control-design.md](superpowers/specs/2026-08-21-app-usage-control-design.md) |
