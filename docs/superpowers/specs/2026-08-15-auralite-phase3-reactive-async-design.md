# AuraLite 阶段三设计：异步与响应式

**Date:** 2026-08-15  
**Status:** Implemented — 2026-08-15（AuraLite `master` 已提交：reactive / async / Bind* / demos）  
**Branch:** `master`（AuraLite）；文档落在 `family_win_desktop/docs/superpowers/specs/`  
**Depends on:** 阶段二 `auralite::ui`（声明式控件树 + Theme）已完成  
**Follows:** 用户确认「阶段三完成后再一次重构 Family Shell」

## 1. 目标与原则

**目标：** 在 `master` 上交付轻量 **Signal / Computed 单向绑定** + **C++20 协程 Awaiter**，且 UI 与日后 Family Shell **共用同一套** `MessageLoopForUI`。

**原则（已确认）：**
- 协程与绑定 **一次交付**，不分两期砍半。
- 绑定档位：**Signal + Computed**（非纯手写 Observable，也非完整 MVVM）。
- **C++ 单向绑定 + UI 事件写回**（不做自动双向、不做 YAML 绑定表达式）。
- 列表：**`Signal<std::vector<T>>` 整表替换**（不做细粒度 ObservableList diff；后续可再叠加）。
- 消息循环：**一套**——`Application` 切到 `MessageLoopForUI`。
- 实现语言：`auralite_ui` 已是 **C++20**；协程与 Signal 均在此标准上实现。老 `AuraLite.UILegacy` / Shell 的 C++14 升级留给迁移窗口。

## 2. 非目标

- YAML / DSL 绑定表达式（如 `text: "${user.name}"`）
- 自动双向绑定 API（`BindTextTwoWay` 等）
- `ObservableList` 增删改细粒度通知
- 完整 MVVM（ViewModel 基类、命令总线、INotifyPropertyChanged 全集）
- YAML 热重载、调试面板（阶段四）
- Family Shell 业务迁移（阶段三验收通过后另开）

## 3. 完成定义

同时满足：

1. **`Application::Run`** 基于 `MessageLoopForUI`；现有 `login_demo` / `ui_gallery` / `theme_test` 等仍可运行。
2. 可 **`co_await`**：投递到 UI 线程、延迟任务；支持「工作线程执行完毕再回 UI」。
3. **`Signal` / `Computed`**：读时追踪依赖；写时通知；订阅可退订；控件/窗口销毁不断悬空回调。
4. **单向绑定辅助**至少覆盖：text、visible、enabled；以及列表 **整表** 绑到 `ItemList` 或 `VirtualList` 之一。
5. **示例** `reactive_demo`（或 gallery 等价页）：事件写 Signal → UI 更新；协程异步拉数 → `Signal<vector>` 整表刷新。
6. **README** 写明阶段三入口、线程约定、单向+事件示例、Awaiter 列表与非目标。

## 4. 架构

采用分层（推荐方案）：

```
auralite::reactive          auralite::async              auralite::ui
┌─────────────────┐       ┌──────────────────┐       ┌────────────────────┐
│ Signal<T>       │       │ ResumeOnUi       │       │ Application(ML UI) │
│ Computed<T>     │       │ Delay(ms)        │       │ BindText / Visible │
│ Observe/Effect  │       │ RunAsync(fn)     │       │ BindEnabled        │
│ Subscription    │       │                  │       │ BindItems(整表)    │
└────────┬────────┘       └────────┬─────────┘       └─────────┬──────────┘
         │                         │                            │
         │                    message_framework                 │
         │                    MessageLoopForUI                  │
         └─────────────────────────┴────────────────────────────┘
```

| 模块 | 职责 | 依赖 |
|------|------|------|
| `auralite::reactive` | 依赖追踪、通知、订阅句柄；**无 HWND** | 标准库（必要时 base） |
| `auralite::async` | 协程 Awaiter，挂 `MessageLoop` / `MessageLoopProxy` | `message_framework` |
| `auralite::ui` 绑定层 | Signal → 控件属性；订阅托管 | `reactive` + 现有控件 |
| `Application` | 创建并 `Run` `MessageLoopForUI`，替代裸 `GetMessage` | `message_framework` |

**构建：** 阶段三仍并入 `auralite_ui`（`AuraLite::UI`）对外一个库；头文件按命名空间分目录，便于日后拆库。

### 4.1 数据流（单向 + 事件）

```
用户点击/输入
    → 控件事件回调
        → signal.Set(x)
            → 依赖图通知
                → Bind* 更新控件属性
                    → 同 turn 合并 Window::Invalidate
```

异步：

```
UI 协程
  co_await RunAsync(load)
  // 或：工作线程结束后隐式/显式 ResumeOnUi
  items.Set(data)          // Signal<vector>
  → BindItems → 整表刷新 ItemList / VirtualList
```

### 4.2 线程约定

- `Signal` / `Computed`：**仅 UI 线程** 读/写（Debug assert）。
- 工作线程只算数据，回 UI 再 `Set`。
- 绑定订阅挂在 `Node` / `Window` 生命周期上，销毁即断开。

## 5. API 草图

### 5.1 `auralite::reactive`

```cpp
template<typename T>
class Signal {
  T Get() const;           // 读时登记依赖
  void Set(T value);       // 相等可跳过；列表可「总是通知」
  const T& Peek() const;   // 不追踪
};

template<typename T>
class Computed {
  explicit Computed(std::function<T()> fn);
  T Get() const;
};

Subscription Observe(std::function<void()> effect);
// RAII 退订；可 Node::OwnSubscription(sub)
```

规则：
- 仅 `Get()` 进入依赖图。
- 同一消息循环 turn 内可合并通知（batch）。
- Debug 检测 effect 内未打断的写环。
- `Signal<std::vector<T>>`：**整表替换**；默认每次 `Set` 通知（避免大 vector 深比较），文档说明可用 `Peek`+手动策略优化。

### 5.2 `auralite::ui` 单向绑定（必达）

| API | 行为 |
|-----|------|
| `BindText(控件, Signal\|Computed<wstring>)` | 更新 text → invalidate |
| `BindVisible(Node&, Signal\|Computed<bool>)` | 无 visible 则阶段三补最小能力 |
| `BindEnabled(…)` | 覆盖有 enabled 语义的控件（至少 Button / 输入类） |
| `BindItems(列表, Signal<vector<…>>)` | 整表刷数据源 / `InvalidateData` |

绑定返回 `Subscription`；推荐 `Node::OwnSubscription`。

**不提供双向 API。** 写回示例：

```cpp
field->on_change([&](const std::wstring& t) { name.Set(t); });
```

（事件名对齐各控件现有 API。）

### 5.3 `auralite::async` Awaiter（必达）

| Awaiter | 含义 |
|---------|------|
| `ResumeOnUi()` | 投递到 UI `MessageLoop` 再续跑 |
| `Delay(ms)` | `PostDelayedTask` |
| `RunAsync(fn)` | 工作线程执行 `fn`，完成后回到 UI 续跑 |

- `SpawnUi(task)`：在 UI 线程启动协程。
- 窗口已销毁：未完成任务 **不再 resume UI**（弱引用 / generation），禁止 UAF。

## 6. 生命周期与错误处理

| 场景 | 约定 |
|------|------|
| Subscription | RAII；析构退订；可托管到 Node |
| Signal 持有者 | 业务或窗口级对象；勿与短命控件强绑生命周期错位 |
| 非 UI 线程读写 Signal | Debug assert；Release 不保证 |
| effect 写环 | Debug 断言；文档禁止 |
| MessageLoop 已退出时 await | 失败/丢弃 resume，不写已毁窗口 |
| 工作线程异常 | 带回 UI 记录或 Demo 提示；不默认进程 `terminate` |
| Invalidate | 同 turn 合并为一次 `Window::Invalidate` |

## 7. 测试与验收

| 层级 | 内容 |
|------|------|
| 单测 / 小 exe | Signal 通知、Computed 依赖、退订、batch Set |
| 集成 | `reactive_demo`：事件写回 + 协程整表替换 |
| 回归 | `ui_gallery` / `theme_test` / `login_demo` 在 MessageLoopForUI 下通过 |

## 8. 文档

README 增加阶段三一节：命名空间、线程约定、单向+事件示例、Awaiter、非目标，以及与阶段四 / Shell 迁移的关系。

## 9. 与后续工作的关系

| 后续 | 关系 |
|------|------|
| 细粒度 ObservableList | 叠在 `reactive` 之上；不推翻 Signal 内核 |
| 双向 / YAML 表达式 | 仅当 Shell 迁移出现明确痛点再开 |
| Family Shell 重构 | **阶段三完成定义达标后** 再开一次迁移 |
| 阶段四工具链 | 热重载 / 调试面板；不阻塞阶段三 |

## 10. 风险

| 风险 | 应对 |
|------|------|
| `Application` 改 MessageLoop 导致 Demo 行为差 | 先改循环再跑全套 Demo；对照消息泵类型 TYPE_UI |
| 老 `message_framework` 与 C++20 协程缝合成本 | Awaiter 只依赖 `PostTask`/`PostDelayedTask`/`MessageLoopProxy` 小面 |
| Computed 依赖图调试难 | 保持 API 面小；提供 Peek；Demo 覆盖主路径 |
| `BindVisible`/`BindEnabled` 控件能力不齐 | 阶段三只补绑定所需的最小 Node/控件字段 |
| 列表整表替换性能 | 文档标明大数据用 VirtualList + 异步分批 Set；不做假 diff |
