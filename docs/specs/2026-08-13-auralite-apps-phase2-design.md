# Family Shell：AuraLite 应用列表窗（阶段 2）设计说明

**日期：** 2026-08-13  
**状态：** 已确认  

## 1. 目标

用 AuraLite Views 替换 Win32 `FamilyShellApps` 自绘窗，行为完整对齐现实现。

## 2. 范围（完整对齐）

- Tab：常用 / 全部  
- 「全部」：加载、扫描状态文案  
- 图标网格：hover / 选中、双击（或双击检测）启动、方向键、Enter  
- 滚轮 + 拖滚动条  
- 右键：打开 / 常用  
- 空态文案；Esc 关闭  

## 3. 非目标

- 不改 Core / RapidJSON  
- 不迁设置 / 密码（阶段 3）  
- 不引入 AuraLite 窗口框资源（无自定义 chrome 的 `Window`）  

## 4. 结构

| 文件 | 职责 |
|------|------|
| `ui/apps_window.h/.cpp` | `WidgetWin` popup（可激活）+ `AppsView` 自绘与交互 |
| `main.cpp` | 扫描 / 收藏 / 启动 / 图标缓存；`ShowAppsWindow` 转调；不再创建 Win32 Apps 窗 |

## 5. 回调边界

View 通过 `AppsWindowCallbacks` 访问数据与动作：`prepare_show`、`get_tab`/`set_tab`、`loading`/`status`、`item_count`/`item_at`、`icon_for_path`、`on_load`、`on_launch`、`on_toggle_favorite`、`is_favorite`。

扫描完成：`PostMessage` 仍到 `g_host`，`HandleAppsScanDone` 后 `RefreshAppsWindow()`。

## 6. 窗口形态

- `WidgetWin`：`WS_POPUP` + `WS_EX_TOOLWINDOW`（**无** `WS_EX_NOACTIVATE`，以支持键盘）  
- 尺寸 780×560，居中；自绘标题区含关闭按钮  
- 图标：`IconForPath` + `BeginPlatformPaint` / `DrawIconEx`  

## 7. 验证

- Debug\|x64 构建  
- 任务条打开应用窗；Tab / 加载 / 滚动 / 启动 / 右键收藏可用  
