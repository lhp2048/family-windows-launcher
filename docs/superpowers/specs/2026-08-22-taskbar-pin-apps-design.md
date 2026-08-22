# 任务栏固定应用设计

**日期:** 2026-08-22  
**状态:** 已实现  
**范围:** Family Shell 自研任务栏（`taskbarMode == "custom"`）

## 1. 目标

在应用面板将应用固定到自研任务栏；任务栏显示应用图标；点击时优先激活已有进程窗口，否则启动；多窗口时弹出与「窗口」切换器同风格、但仅含该应用窗口的选择面板。

成功标准：

- 应用面板右键可「添加到任务栏」/「取消固定」
- 任务栏固定图标右键可「打开」/「取消固定」
- 固定列表与「常用」独立持久化
- 0 / 1 / ≥2 个匹配窗口时行为符合 §4
- 未进入管控或未固定的应用行为不变

## 2. 非目标（首版已部分超出）

首版文档曾排除拖拽排序；**现已支持**固定图标拖动改序（见 §3.3）。仍非目标：

- 运行中角标、进度叠加、Jump List
- 固定到 Windows 系统任务栏
- 桌面图标 / 应用管控列表上的固定入口
- 将「常用」与任务栏固定合并为同一列表

## 3. 产品行为

### 3.1 入口

| 位置 | 操作 |
|------|------|
| 应用面板（常用 / 系统 / 自定义）右键 | 未固定 →「添加到任务栏」；已固定 →「取消固定」；保留现有「打开」「加入/取消常用」等 |
| 任务栏固定图标右键 | 「打开」「取消固定」 |
| 任务栏固定图标左键 | §4 激活或启动 |
| 任务栏固定图标拖动 | 改 `taskbarPins` 顺序并持久化（系统三芯片不可拖） |

系统三芯片（设置 / 应用 / 窗口）行为不变。仅自定义任务栏模式显示固定图标。

### 3.2 数据

- `AppConfig.taskbarPins: vector<ShortcutEntry>`（`title` + `path`）
- 与 `favorites` 独立；JSON 键名 `taskbarPins`
- 稳定身份：普通应用用 `NormalizeUsageAppId`；**WindowsApps** 另按包家族名 + exe 名 / 窗口 AUMID 关联进程窗口
- 去重：同一归一化 appId（或等价包身份）至多一条
- 上限：最多 12 个；超出 Toast 提示

### 3.3 任务栏布局

- 固定图标排在系统三芯片**右侧**，顺序 = `taskbarPins` 数组；**可拖动排序**
- 拖动反馈：源槽虚线占位、跟随幽灵图标、插入竖线
- 图标：复用应用面板图标管线
- 与右侧时钟/电池保持间距；空间不足时截断可见 pins，优先保证时钟

## 4. 左键：激活或启动

对点击项的 `path`：

1. 解析快捷方式目标（若有）；计算路径身份（`NormalizeUsageAppId`）
2. 枚举顶层窗口：Alt-Tab 候选规则（同窗口切换器）
3. 命中条件（`EnumWindowsForAppPath`）：
   - 进程路径归一化等于 pin 路径身份；或
   - **WindowsApps**：包家族名 + exe 文件名一致；或
   - 窗口 AUMID 属于该包家族（含 ApplicationFrameHost）
4. 启动：普通 `ShellExecute`；WindowsApps 优先 **AUMID**（`shell:AppsFolder\...` / `ActivateApplication`）
5. 分支：
   - **0 个** → 启动（含应用管控拦截）
   - **1 个** → `ActivateHwnd`
   - **≥2 个** → `ShowAppWindowPicker(path)`（§5）

## 5. 多窗口选择面板

- 复用窗口切换器 UI，按路径/包身份过滤
- 点击卡片 → 激活 → 关闭面板

## 6. 技术方案要点

| 模块 | 改动 |
|------|------|
| Core `config` / `json_util` | `taskbarPins` 读写 |
| `main.cpp` | Toggle pin、ActivateOrLaunch、`LaunchPath`（含商店包）、Reorder |
| `apps_window` | 右键固定；固定单元格网格 |
| `task_strip` | pin 绘制、拖排序、时钟/日历 |
| `window_switcher` | `EnumWindowsForAppPath` / AUMID·包家族匹配 |

## 7. 已拍板摘要

| 项 | 选择 |
|----|------|
| 入口 | 应用面板右键 + 任务栏图标 |
| 与常用 | 分开存储 |
| 多窗口 | 复用切换器，按 path 过滤 |
| 排序 | 拖动 `taskbarPins` |

## 8. 风险与后续

- 商店应用：已用包家族 / AUMID；极端包结构仍可能需补清单解析  
- 多进程同品牌：仍按 exe/包身份严格匹配  
- 后续：运行指示点、Jump List  
