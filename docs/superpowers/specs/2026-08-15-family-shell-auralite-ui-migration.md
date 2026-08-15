# Family Shell：从 AuraLite Views（2.x）迁移到 `auralite::ui`（master）说明

**Date:** 2026-08-15  
**Status:** Guide — 待开迁移实施  
**Baseline:** 主仓分支 **`2.x`**，子模块 `3rd-party/AuraLite` 钉在 AuraLite **`2.x`**（Views + Direct2D；产物 `AuraLite.UI.lib` + `AuraLite.Base.lib`）  
**Depends on:** AuraLite 阶段二（声明式 UI）+ 阶段三（reactive/async）已在 AuraLite **`master`** 交付；迁移时再把子模块切到 `master` / 新栈 `AuraLite::UI`  
**Related:**

- [`CODING.md`](../../3rd-party/AuraLite/CODING.md) — 新老编码风格（`master` 上更完整；`2.x` 以 Views 老栈为主）  
- [`2026-08-15-auralite-phase3-reactive-async-design.md`](./2026-08-15-auralite-phase3-reactive-async-design.md) — 阶段三（非目标含 Shell 迁移）  
- [`docs/specs/2026-08-13-auralite-ui-migration-design.md`](../specs/2026-08-13-auralite-ui-migration-design.md) — **上一轮**迁到 Views（已完成；本文是下一轮）

---

## 0. 当前基线（硬事实，先读）

| 项 | 现状（主仓 `2.x`） | 迁移目标 |
|----|-------------------|----------|
| AuraLite 分支 | **`2.x`**（Views + D2D，GDI+ 已移除） | **`master`**（`auralite::ui` + reactive/async） |
| 链接库 | `AuraLite.UI.lib`（Views）+ `AuraLite.Base.lib` | 新栈 **`AuraLite.UI.lib`（`AuraLite::UI` / `auralite_ui`）** — 注意与 2.x 同名不同物；`master` 上 Views 改名为 `UILegacy` |
| API | `view::View` / `WidgetWin` / `gfx::Canvas`（D2D） | `auralite::ui::*` fluent + `Bind*` |
| 语言 | MSVC **C++14** | **C++20** |
| 「库已升级」含义 | 画布已是 D2D，**仍是 Views**，**不是** `auralite::ui` | 业务窗体全部离开 `view_framework` |

**库名消歧：** AuraLite `2.x` 的 Views 静态库叫 `AuraLite.UI.lib`。AuraLite `master` 把该目标改名为 `AuraLite.UILegacy.lib`，并把新声明式栈命名为 `AuraLite.UI.lib`。Shell 迁 `master` 时链接项必须跟着改，不能只 bump submodule。

---

## 1. 目标

把 Family Shell **窗口 UI** 从 Chromium Views（`view::` / AuraLite **2.x** 的 `AuraLite.UI`）一次性迁到新栈：

| 项 | 现状（老 / 2.x） | 目标（新 / master） |
|----|------------------|---------------------|
| UI 库 | `AuraLite.UI.lib`（Views）+ `AuraLite.Base.lib` | **`AuraLite.UI.lib`（`AuraLite::UI` / auralite）** + 传递依赖（D2D / yaml-cpp / Base·MessageLoop）；Views 仅以 `UILegacy` 临时双链 |
| API | `view::View` / `WidgetWin` / `GetXxx` | `auralite::ui::*` fluent + `Bind*` + 可选 YAML/DSL |
| 语言 | MSVC C++14 | **C++20**（协程 / Signal） |
| 主题 | 散落 / ResourceBundle 习惯 | `auralite::ui::Theme` |
| 异步 | `PostTask` / `PostDelayedTask` 手写 | 可继续用 MessageLoop；新逻辑优先 `auralite::async` |
| 状态刷新 | 手动 Invalidate / 设控件属性 | `Signal` / `Computed` + 单向 `Bind*` + 事件写回 |

**不变：**

- `FamilyShell.Core` 不依赖 AuraLite（壳逻辑、配置、托盘系统能力仍在 Core / 现有 Win32）。
- 不做 WinUI / WebView2。
- 不做 YAML 绑定表达式、自动双向绑定（阶段三非目标仍适用）。

**完成标志：**

1. `FamilyShell.App` **不再链接** `AuraLite.UILegacy` / 不再 `#include` `view_framework`（且不再依赖 2.x 语义下的 Views `AuraLite.UI`）。  
2. 任务条、应用列表、设置、密码框、Alert 等现有 AuraLite 窗体均在 `auralite::ui` 下可用。  
3. 进程内 **一套** `MessageLoopForUI`；与 `auralite::ui::Application` / Demo 约定一致。  
4. Debug|x64 可构建；主路径冒烟通过。

---

## 2. 现状清单（要迁什么）

### 2.1 链接与工程

- `FamilyShell.App.vcxproj`：`AuraLite.UI.lib` + `AuraLite.Base.lib`（**2.x Views**）
- Include：`$(AuraLiteRoot)`（整仓根）
- 语言：与 AuraLite 2.x 对齐的 C++14
- 子模块：`3rd-party/AuraLite` → `origin/2.x`

### 2.2 UI 模块（`src/FamilyShell.App/ui/`）

| 模块 | 现状要点 | 迁移难度（粗估） |
|------|----------|------------------|
| `task_strip.*` | `view::View` 自绘条；`Widget::CreatePopupWidget`；`MessageLoop` 定时/投递；自建 `AtExitManager` | 高（置顶条 + 弹出 + 定时） |
| `apps_window.*` | `view::View` + 自定义 `WidgetWin`；键盘导航；滚轮 | 高 |
| `settings_window.*` | `view::View` 表单/列表 | 中 |
| `password_prompt.*` / `alert_box.*` | 对话框式 Views | 中 |
| `modal_loop.*` | 嵌套 `MessageLoop` / 模态 | 中（对齐新窗消息泵） |
| `lunar_util.*` | 与日历展示相关；视是否绑 Views | 低～中 |

### 2.3 进程入口（`main.cpp`）

- `InitAuraRuntime()`（AtExit / 资源等）
- `MessageLoop(TYPE_UI)` + `MessageLoopForUI::Run(&AcceleratorHandler)`
- 仍有大量 **Win32 宿主**（托盘、Host 窗、部分自绘）——迁移 UI 窗体时不必一次清掉所有 Win32

### 2.4 2.x 上已踩过、迁新栈时须对等的行为

| 坑 | 对策（迁 `auralite::ui::Window` 时仍适用） |
|----|--------------------------------------------|
| 从 `WS_EX_NOACTIVATE` 任务条同步 `CreateWindow`/`Show` | 延迟到 `PostTask` / 宿主 `PostMessage` 后再开窗 |
| `Show` 后立刻 `WA_INACTIVE` 把窗藏掉 | 显示后短宽限期忽略失活；再恢复失焦自动隐藏 |
| `BeginPlatformPaint` 在 `WM_PAINT` 中途重建 D2D RT | 自绘/图标避免中途 GDI；图标走 CPU bitmap → `DrawBitmap` |
| D2D 单槽位图缓存按已释放像素指针命中 | 按路径缓存 `Bitmap` 生命周期，或禁用错误地址缓存 |

---

## 3. 概念对照表

| 老（Views / 2.x） | 新（`auralite::ui` / master） |
|-------------------|------------------------------|
| `view::View` 子类 + `Paint`/`OnPaint` | `auralite::ui::Node` 子树；优先组合现成控件，少自绘 |
| `view::Widget` / `WidgetWin` | `auralite::ui::Window`（`Create` + `SetRoot`） |
| `CreatePopupWidget` | `Window::SetPopup` / 独立小 `Window`（按场景选型） |
| `SetBounds` / LayoutManager | `Column`/`Row`/`Absolute`/… + `fill_*`/`fixed_*`/`hug_*` |
| `Label` / `Textfield` / `Checkbox`…（view::） | 同名概念在 `auralite::ui`（API 为 fluent） |
| 手动改文案再 `SchedulePaint` | `Signal` + `BindText` / `BindVisible` / … |
| `MessageLoop::PostTask` | 可保留；新异步优先 `SpawnUi` + `co_await Delay/RunAsync(..., alive)` |
| `gfx::Canvas`（Views 路径，2.x 为 D2D） | `auralite::Canvas`（D2D，由 `Window` 持有） |
| `ResourceBundle` / 散落色 | `Theme::Set` / YAML 主题 |
| `AcceleratorHandler` + `Run` | `auralite::ui::Application::Run()` 或显式 `MessageLoopForUI`（二选一，见 §4） |

编码风格细则见 AuraLite [`CODING.md`](../../3rd-party/AuraLite/CODING.md) §0 / §9（以 `master` 文档为准）。

---

## 4. 运行时与工程改造要点

### 4.1 链接

```
# 迁移后（AuraLite master 示意）
AuraLite.UI.lib          # 新栈 auralite::ui（内含 reactive + async，链 D2D）
AuraLite.Base.lib        # 仍可能需要：MessageLoop / AtExit
# 临时双链（切片期可）
AuraLite.UILegacy.lib    # master 上的 Views；最终删除
# 从 2.x 基线迁走时删除的是「2.x 语义的 Views AuraLite.UI」，不是新栈同名库
```

CMake 侧对应：`AuraLite::UI`（+ 传递 `AuraLite::D2D`、yaml-cpp、Base）。  
vcxproj 需补：C++20、以及 D2D 系统库（若未由 `.lib` 传递完整，对照 `reactive_demo` / `ui_gallery` 链接项）。

### 4.2 消息循环（一套）**【Step 0 阻塞】**

现状：Shell 已自建 `MessageLoopForUI`。  
新栈 Demo：`Application::Run()` 内部也是 `MessageLoopForUI`，且带 **static `AtExitManager`**。

迁移约定：

1. **进程只保留一个 UI MessageLoop**（继续由 `wWinMain` 拥有即可）。  
2. **不要**在已有 Shell `AtExitManager` 的进程里再调会创建第二个 manager 的路径；`Application::Run` 的 static AtExit 需在迁 Shell 前改成「可选 / 外层已有则跳过」（阶段三已知债）。**不修不开迁。**  
3. 窗体用 `auralite::ui::Window`，**不要**再 `Run` 第二套顶层循环；模态用现有 `modal_loop` 思路对齐到同一 `MessageLoopForUI`。

### 4.3 `AtExitManager`

- 今日：`task_strip` / `InitAuraRuntime` 可能 `new AtExitManager`。  
- 目标：进程级 **单一** manager（`wWinMain` 栈上或明确单例）；子模块禁止再 `new` 第二份。

### 4.4 生命周期与异步

- 每个 `auralite::ui::Window` 使用 `alive_flag()`；`co_await Delay/RunAsync/ResumeOnUi(..., alive)`。  
- 订阅：`Node::OwnSubscription(Bind…)`，随控件树释放。  
- 禁止 MSVC 临时 lambda 协程（见 CODING / README）。

### 4.5 DPI / 主题

- 继续进程 DPI-aware（现有 `wWinMain` 逻辑可留）。  
- 壳 UI 色与字体迁到 Theme（Light/Dark 或壳专用 YAML），避免再散落 `ColorF::FromRgb`。

---

## 5. 推荐迁移顺序（一次迁移窗口内分步合入）

整体仍是「阶段三后 **一次** 重构」，实施时按可回滚切片推进。建议在主仓从 **`2.x` 拉出 `migrate/auralite-ui`（或直接在 `main`）**，子模块切到 AuraLite `master` 后再改代码。

| 步骤 | 内容 | 验收 |
|------|------|------|
| **0. 前置（阻塞）** | 修 `Application::Run` / AtExit 与 Shell 共存；App 工程可链 master 新 `AuraLite::UI`；空窗在现有 MessageLoop 上 Create/Show（对照 `ui_gallery` 链接项） | 空窗可显示；无双 AtExit 崩溃 |
| **1. 基础设施** | 统一 AtExit；C++20；链接与 include；去掉对 `view_framework` 的新依赖 | 编译通过；老窗暂仍可用或 feature flag |
| **2. Alert / Password** | 最小对话框先迁（面积小、依赖少） | 解锁/提示主路径可用 |
| **3. Settings** | 表单 + 列表用 Column/控件 + Bind | 设置读写与现网一致 |
| **4. Apps 窗** | VirtualList/ItemList + 键盘/滚轮；替换自定义 `WidgetWin`；保留 §2.4 行为 | 打开应用、导航、关闭、图标稳定 |
| **5. Task strip** | 底栏 + popup；定时用 `Delay` 或保留 PostDelayedTask；保留延迟开窗 | 显示/隐藏、点应用/设置、与托盘共存 |
| **6. 收尾** | 删除 `UILegacy` / 2.x Views 链接与 `view::` 源；清 ResourceBundle 仅 Views 所需部分（若有） | 无 `view_framework` 引用；冒烟清单全过 |

允许短期 **双链**（新 UI + UILegacy）只为切片合入；**禁止**长期双 API 写新功能。

---

## 6. 实现模式建议

### 6.1 窗口骨架（已有 MessageLoop 上的最小空窗）

```cpp
// 示意：在已有 MessageLoopForUI 线程上（不要 Application::Run）
auralite::ui::Window window;
window.Create(L"Apps", w, h);
auto root = std::make_unique<auralite::ui::Column>();
// … AddChild / Bind* …
window.SetRoot(std::move(root));
ShowWindow(window.hwnd(), SW_SHOW);
```

Step 0 建议先在临时 TU 里做到：现有 `wWinMain` 循环不改 → 链 master `AuraLite::UI` → 上述空窗能显示。链接项以 `examples/ui_gallery` / `reactive_demo` 为准。

### 6.2 状态

- 窗级 `shared_ptr` Model：持有 `Signal` / `Computed`。  
- UI 事件 → `Signal::Set`；展示 → `BindText` / `BindItems` / `BindVisible` 等。  
- 多字段同 turn 更新用 `Batch`。

### 6.3 列表

- 大数据：`VirtualList` + `Signal<vector<…>>` **整表替换**（阶段三约定）。  
- 需要行内控件再考虑 `ItemList` 模板。

### 6.4 与 Core 的边界

- 继续：UI 调 Core API / 回调；Core 不 include `auralite::ui`。  
- 跨线程结果回 UI：`RunAsync` 或现有 PostTask，回 UI 后再 `Set` Signal。

---

## 7. 风险与对策

| 风险 | 对策 |
|------|------|
| AtExit / MessageLoop 双份 | **Step 0 阻塞**：先改 AuraLite `Application::Run`；Shell 只保留一份 |
| `AuraLite.UI.lib` 同名异物（2.x Views vs master 新栈） | 切 submodule 与改 vcxproj **同一 PR**；对照 CMake 目标名 |
| 任务条置顶 / 多屏 / 与系统栏抢位 | 对照现 `task_strip` 几何与样式；单独冒烟 |
| 自定义 `WidgetWin` 行为（激活、消息） | 用 `Window` + 必要 Win32；对等 §2.4 |
| C++20 与工程其它 TU | 仅 App（或 UI 相关工程）升 C++20；Core 可维持原标准 |
| 包体积 / 链接 D2D | 对照 Demo；去掉 Views 后净增量可接受 |
| 回归面大 | 按 §5 切片 + 每步手工清单；必要时 feature flag 回滚单窗 |

---

## 8. 非目标（本迁移不做）

- 把 Core 改成依赖 AuraLite  
- 重写托盘 / Host 等纯 Win32 壳为 `auralite::ui`（除非挡路）  
- YAML 热重载、调试面板（阶段四）  
- ObservableList 细粒度 diff、自动双向绑定  
- 与 `1.x`/`2.x` 分支二进制兼容（迁移完成后主线跟 AuraLite `master`）

---

## 9. 验收清单（建议）

- [ ] 链接仅为 master 新栈 `AuraLite.UI`（+ Base 如需要）；无 `UILegacy` / 无 `view::`  
- [ ] 启动：MessageLoop + 单一 AtExit；无二次 manager 崩溃  
- [ ] 任务条显示/隐藏、打开应用列表与设置  
- [ ] 应用列表：滚轮、键盘、启动项、图标与路径一致  
- [ ] 设置：读写配置与现网一致  
- [ ] 密码框 / Alert 模态可用  
- [ ] 关窗 / 退出进程无 UAF（异步路径传 `alive_flag`）  
- [ ] Debug|x64 构建通过  

---

## 10. 参考实现

| 用途 | 位置 |
|------|------|
| 窗 + 控件面 | `3rd-party/AuraLite/examples/ui_gallery`（需 submodule 在 `master`） |
| Signal / Bind / 异步 | `examples/reactive_demo`、`reactive_gallery` |
| 主题 | `examples/theme_test`、Theme YAML |
| 风格 | `3rd-party/AuraLite/CODING.md` §9 |

---

## 11. 文档关系

| 文档 | 角色 |
|------|------|
| 本文 | **Shell（基线 2.x Views）→ 新 UI（master）** 迁移说明 |
| 主仓分支 `2.x` | 冻结「基于 AuraLite 2.x」的可运行壳 |
| `2026-08-13-auralite-ui-migration-design.md` | 历史：Win32 → Views（已完成） |
| 阶段二 / 三 specs | 库能力边界；Shell 业务不在库阶段交付 |

实施前：先合入 AuraLite AtExit/`Application::Run` 与 Shell 共存修复（§4.2），再开「迁移实施 plan」（按 §5 拆 PR）。
