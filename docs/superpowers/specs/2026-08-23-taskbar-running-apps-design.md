# 任务栏「运行中应用」完整设计

**日期：** 2026-08-23  
**状态：** 待实现  
**依赖：** 自研任务栏（`taskbarMode == "custom"`）、现有 `taskbarPins` / `window_switcher`

## 1. 目标

在自研任务栏上，除固定应用外，**按应用合并**展示所有运行中的窗口（类似 Windows 10/11 任务栏「当前任务」）。用户可在**高级设置**用开关启用/关闭；关闭时保持现有「仅固定图标 + 固定项运行横线」行为。

## 2. 已确认的产品决策

| 项 | 决策 |
|----|------|
| 合并粒度 | 按应用（path / appId）；多窗口左键 → `ShowAppWindowPicker` |
| 布局 | 左：系统三芯片 → 固定区 → 未固定运行区 → 右：托盘 |
| 未固定排序 | 会话内按**首次出现**顺序，排在固定区右侧 |
| 溢出 | `»` 按钮；**固定优先**占可见位，未固定先进入溢出 |
| 横线 | 有窗口：短灰线；前台属该应用：宽 accent（固定/未固定一致） |
| explorer | 仅 `CabinetWClass` / `ExploreWClass`；禁止 EndTask 壳窗口 |
| 设置 | **高级** Tab 内 Checkbox 开关（需验密，与会话内其它高级项一致） |

## 3. 设置项

### 3.1 配置字段

```cpp
// AppConfig
bool taskbarShowRunningApps = false;  // JSON: "taskbarShowRunningApps"
```

- **默认 `false`**：与现网行为一致，升级无感。
- 仅当 `taskbarMode == "custom"` 时生效；系统任务栏模式下 UI 可显示但 **禁用（灰）** 或隐藏并提示「需自研任务栏」。

### 3.2 设置 UI（高级 Tab）

位置：在「任务栏：系统 / 自研」两个选项**下方**，「恢复桌面」按钮**上方**。

| 控件 | 文案（建议） |
|------|----------------|
| Checkbox | **显示运行中应用** |
| 辅助说明（可选小字） | 在任务栏显示未固定的已打开应用，按应用合并 |

行为：

- 与其它高级项一样：进入高级 Tab 需密码；修改后点「应用」写入 `AppConfig` 并 `SaveConfig`。
- `on_apply`：`RefreshTaskStrip()` + 若已实现 `TaskbarModel`，立即 `RebuildTaskbarModel()`。
- 关闭开关：未固定运行槽消失，仅保留 `taskbarPins`；不删 pins 配置。

### 3.3 SettingsState 映射

```cpp
// settings_window.h
struct SettingsState {
  // ...
  bool taskbar_show_running_apps;
};
```

`load_state` / `on_apply` 与 `AppConfig.taskbarShowRunningApps` 双向同步。

## 4. 架构（方案 B）

```
AppConfig.taskbarShowRunningApps
        │
        ▼
TaskbarModelBuilder（main 或 taskbar_model.cpp）
  · RebuildTaskbarModel()  ← 事件 / debounce / 兜底定时
  · 输出 vector<TaskSlot> + overflow + active_slot
        │
        ▼
TaskStripPanel
  · 只读 slots 绘制；Paint 内禁止 EnumWindows
```

### 4.1 TaskSlot（示意）

```cpp
struct TaskSlot {
  enum class Kind { Pinned, Running };
  Kind kind;
  std::wstring path;       // app key
  std::wstring title;      // 显示用（首窗标题或 pin title）
  std::vector<HWND> hwnds;
  bool running;            // hwnds 非空
  bool active;             // 前台属于该应用
  bool pinned;             // kind == Pinned
};
```

固定区：`taskbarPins` 顺序，无窗口也保留图标。  
运行区：`taskbarShowRunningApps && 有 Alt-Tab 候选窗` 时，枚举结果去掉已在 pins 的 appKey，按 first_seen 追加。

## 5. 实时检测与性能

**原则：事件驱动 + debounce + 绘制只读缓存。**

| 层级 | 触发 | 动作 |
|------|------|------|
| 结构 | Shell Hook / WinEvent（CREATE、DESTROY、SHOW、HIDE） | `model_dirty`，debounce **150ms** → `RebuildTaskbarModel()` |
| 前台 | `EVENT_SYSTEM_FOREGROUND`（可复用 usage_overlay 模式） | 仅更新 `active`，`Invalidate` 任务栏 |
| 兜底 | 现有 1s 任务栏定时器 | 若 `model_dirty` 或距上次 rebuild >2s → rebuild |
| 绘制 | Paint | **只**画 `slots[]`，禁止 `EnumWindowsForAppPath` |

性能约束：

- 全量 `EnumWindows` **最多 ~5–10 次/秒**（debounce 合并 burst）。
- 图标按 `path` 缓存（现有 `g_pin_images`）。
- 与 `taskbarShowRunningApps == false` 时：不挂 Shell Hook（或 hook 仍更新 pin 横线所需的最小状态，但不建 running 槽）。

## 6. 交互（开关开启时）

| 操作 | 行为 |
|------|------|
| 左键 | 0 窗：仅固定项可 `ActivateOrLaunch` 启动；1 窗：`ToggleAppWindowFromTaskbar`；多窗：Picker |
| 右键 | 打开 / 关闭窗口 / 固定或取消固定（未固定项多「固定到任务栏」） |
| 拖动 | 仅 **固定区** 可排序持久化；未固定区不可拖 |
| 溢出 `»` | PopupHost 列出隐藏槽，点击等同左键 |

## 7. 文件改动（实现阶段）

| 区域 | 文件 |
|------|------|
| 配置 | `config.h`, `json_util.cpp` |
| 设置 | `settings_window.h/cpp`, `main.cpp`（load/apply） |
| 模型 | 新建 `taskbar_model.h/cpp`（或 `main` 内命名空间） |
| 检测 | `taskbar_model.cpp` 或 `taskbar_watcher.cpp`（Shell Hook + FG hook） |
| UI | `task_strip.cpp`（槽位绘制、溢出、`»`） |
| 复用 | `window_switcher.cpp`（`AltTabCandidate`、`EnumWindowsForAppPath`、explorer 特殊逻辑） |

## 8. 分阶段实现

1. **Phase 0（本设计）**：配置 + 高级开关 + JSON；`task_strip` 读 flag 但行为不变。  
2. **Phase 1**：`TaskbarModel` + 1s rebuild；运行区 UI + 溢出；无 Shell Hook。  
3. **Phase 2**：Shell Hook + debounce；Foreground 即时横线；移除 Paint 内枚举。

## 9. 验收

- [ ] 高级 Tab 开关默认关；应用后持久化；自研任务栏下开/关行为正确。  
- [ ] 开：未固定运行应用出现在固定区右侧；关：仅 pins。  
- [ ] 多窗口合并；溢出 `»`；固定优先可见。  
- [ ] 横线：运行 / 前台正确；explorer 不崩、不关壳。  
- [ ] 开/关窗 ~200ms 内更新；空闲 CPU 无明显 EnumWindows 风暴。
