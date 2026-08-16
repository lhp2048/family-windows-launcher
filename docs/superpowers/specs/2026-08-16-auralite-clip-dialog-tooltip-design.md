# AuraLite P1：容器裁剪 + 无边框 Dialog + Tooltip

**Date:** 2026-08-16  
**Status:** Approved for planning  
**Approach:** 方案 1 — 库原语。`Node::clip_children`；`Window::CreateDialogWindow` + `RunModal` / `EndModal`；`Node::tooltip` + Window 延迟分层 HWND。不新建 `Dialog` 类，不走 `PopupHost`。

> 不叫 `CreateDialog`：`windows.h` 把它宏成 `CreateDialogW`，成员函数会编不过。

## 目标

1. **Column / Row / Tile 默认裁剪子节点绘制**到自身 `bounds`，消除「画得出、点不到」的溢出。
2. **无边框模态 Dialog：** `CreateDialogWindow` 一次给出 Family Shell 现用的无标题栏 HWND；`RunModal` 嵌套泵；`EndModal` 返回结果码且不 `WM_QUIT` 进程。
3. **Tooltip：** 节点文本 + hover 延迟后出现，不抢焦点。

DIP 契约与 P0 相同：YAML / Node / `CreateDialogWindow(w,h)` 为 DIP；HWND 放置与鼠标为像素，只在 Window 边界换算。

## 非目标

- 新栈 UIA / MSAA
- 系统标题栏对话框、`DialogBox` 资源模板、库提供的确定/取消条
- 遮罩层 Node、圆角 clip、`overflow: visible|hidden|scroll` 三态
- 焦点环专用 overflow 通道
- Tooltip 富文本、多行、交互、键盘焦点提示、跟随光标每帧移动、可配置延迟
- 全局挂钩替换 `MessageBox`
- 登录窗 / 主窗 / 开始菜单改成 Dialog

## 架构

```
YAML / fluent
  tooltip: "..."     → Node::tooltip_
  clip: false        → Node::clip_children_（未写则用类型默认）
        │
        ▼
Node 树
  Paint：clip 开则 PushAxisAlignedClip(bounds) 再画孩子
  HitTest：不改（已按自身 bounds 拒绝）
        │
        ▼
Window
  Create / CreatePopup      — 已有
  CreateDialogWindow(owner,w,h) — WS_POPUP 无标题栏，相对 owner 居中
  RunModal() → int          — 禁 owner + 嵌套 MessageLoopForUI
  EndModal(code)            — 关窗并退出本层嵌套泵
  hover 计时 → Tooltip HWND（NOACTIVATE | LAYERED | TOOLWINDOW）
```

`PopupHost` 仍只服务菜单。Tooltip 与 Dialog 都不是菜单栈。

---

## 裁剪

### 默认

| 类型 | `clip_children` 默认 |
|------|----------------------|
| `Column` / `Row` / `Tile` | `true`（构造函数设置） |
| `Node` 及其余控件、`Absolute` | `false` |
| `ScrollView` / 列表 / `TextArea` | 已有自己的 clip，**不改** |

`Tab` 不改默认（不是本档容器列表）。

### API

```cpp
Node& clip_children(bool v);  // 默认 false
bool clip_children() const;
```

YAML（所有类型、在 `yaml_loader` 公共属性处）：

- 未写 `clip`：保持该类型 C++ 默认。
- `clip: false` / `clip: true`：覆盖。

### 绘制

`Node::Paint`：

1. 不可见则返回。
2. 若有 `bg_`，`FillRect(bounds_)`（背景不受子 clip 影响）。
3. 若 `clip_children_`：`PushAxisAlignedClip(bounds_)`（border box，含 padding 区域）。
4. 按序画可见孩子。
5. 若第 3 步 push 过：`PopAxisAlignedClip`。

子类 override `Paint` 时：要么调用 `Node::Paint`，要么自己 push/pop。clip 栈必须配对。

### 命中

不改 `HitTest`。点在父 `bounds` 外已经返回 `nullptr`，溢出区域本来就点不到。本档只修绘制泄漏。

### Family Shell `AppsGrid`

**保留** `AppsGrid::Paint` 里的 `PushAxisAlignedClip(bounds_)`。

`AppsGrid` 是自定义 `Node`，格子在 `Paint` 里直接画，不是 Column 的子节点溢出。父 `Column` 默认 clip 只能裁到 Column 整框，挡不住格子画进上方 header。删掉这层 clip 会回归 header 被盖住。

---

## Dialog

入口仍是 `Window`。`popup_mode_` 留给菜单；Dialog 用独立的 `dialog_mode_`。

### API

```cpp
struct DialogOptions {
  bool topmost = true;       // Family Shell 锁屏/置顶
  bool center_on_owner = true;
};

bool CreateDialogWindow(HWND owner, int width, int height,
                        const DialogOptions& opt = {});
// optional title：任务栏/辅助技术用，默认空。无标题栏，用户看不见。
bool CreateDialogWindow(HWND owner, const wchar_t* title, int width, int height,
                        const DialogOptions& opt = {});

int  RunModal();            // 阻塞到 EndModal；返回结果码
void EndModal(int result);  // 关窗并退出本层嵌套泵
int  modal_result() const;
bool is_dialog() const;
```

`width` / `height` 为 **DIP**，外框像素用与 `Create` 相同的 `ceil(PxFromDip)`。

禁止：先 `Create` 再改 style。必须一开始就是无边框 popup，避免闪标题栏，也避免 Family Shell 今日 `StyleDialogWindow` 把 DIP 尺寸当像素 `SetWindowPos`（高 DPI 下会把窗口缩回去）。

### 窗口样式

- Style：`WS_POPUP | WS_CLIPCHILDREN`，无 caption / thickframe / sysmenu。
- Ex：默认 **不要** `WS_EX_TOOLWINDOW`（与 Family Shell 一致，可进 Alt+Tab）。`topmost` 时加 `WS_EX_TOPMOST`。
- **不是** layered：普通 HWND RT（要激活、IME、键盘）。
- 创建成功后 `set_quit_on_close(false)`，避免 `WM_DESTROY` 对进程泵 `PostQuitMessage`。
- Owner：`CreateWindowEx` 的 `hWndParent` 传 `owner`（可为 null）。

### 位置

- `center_on_owner && owner`：对话框外框中心对齐 owner **窗口矩形**中心（`GetWindowRect`，屏幕像素）。
- 否则：光标所在显示器的 **工作区** 中心。
- 不要用 `SM_CXSCREEN`（多屏错误）。夹到该显示器工作区内，避免标题被裁到屏外。

`WM_DPICHANGED`：按普通窗口用系统建议矩形（与 `Create` 相同），不走 popup 的「按内容 Measure」。

### `RunModal`

前置：`hwnd_` 已创建且 `dialog_mode_`。否则返回 `IDABORT`（Win32 惯例，值为 3）。

1. 需要 `MessageLoopForUI::current()`。没有（单元测试未起泵）→ 不阻塞，返回 `IDABORT`。
2. 记下 `owner_`；若 owner 有效则 `EnableWindow(owner, FALSE)`。
3. 显示并抢前台：沿用 Family Shell `ActivateDialogHwnd`（`AllowSetForegroundWindow` + 必要时 `AttachThreadInput` + `SetForegroundWindow` / `SetFocus`）。
4. 嵌套 `MessageLoopForUI::current()->Run(&ModalDispatcher)`。
5. Dispatcher：焦点不在本对话框、其子控件、或本对话框 owner 的 IME 窗口时，抢回本 HWND。翻译并分发消息。
6. 泵退出后：若 owner 仍有效则 `EnableWindow(owner, TRUE)`；返回 `modal_result_`。

结果码默认 `IDCANCEL`。调用方用 `IDOK` / `IDYES` / `IDNO` 等即可，库不解释含义。

### `EndModal`

1. `modal_result_ = result`。
2. 若尚未进入 `RunModal`：只记结果，若有 HWND 则 `DestroyWindow`，不碰 MessageLoop。
3. 若正在 `RunModal`：`DestroyWindow`（若还在），然后 `MessageLoop::current()->Quit()`。只退出**本层**嵌套 `Run`，不 `PostQuitMessage` 进程。

可重入：Settings 开着时再 `CreateDialogWindow`+`RunModal` 告警盒，允许。禁用链按各自 owner 走。内层 `Quit()` 只结束内层。

Esc：`dialog_mode_` 且无控件把 Esc 当输入时，`VK_ESCAPE` → `EndModal(IDCANCEL)`。`TextField` 不把 Esc 当字符；若某控件日后要吃 Esc，在 `OnKey` 里处理并让 Window 不再默认关（本档：Window 在节点 `OnKey` 之后，若仍是 dialog 且未 `EndModal`，再处理 Esc）。更简单的约定：**Window 在 DispatchKey 末尾**，若 `dialog_mode_` 且 `VK_ESCAPE` 且尚未销毁，则 `EndModal(IDCANCEL)`。控件若已 `EndModal`，HWND 已没，不会走第二次。

关闭路径（点不到系统关闭按钮时仍可能 `DestroyWindow` / Alt+F4）：`WM_DESTROY` 若 `dialog_mode_` 且正在 modal，视为 `EndModal(modal_result_ 若已设，否则 IDCANCEL)`，并保证 owner 解禁。

### Family Shell 迁移

| 现状 | 改为 |
|------|------|
| `alert_box` / `password_prompt` / `settings_window` 的 `Create` + `StyleDialogWindow` + `RunModalLoop` | `CreateDialogWindow` + `RunModal`；按钮/关闭调 `window.EndModal(...)` |
| `StyleDialogWindow` | 删除 |
| `modal_loop.cpp/.h` | 删除；实现进 AuraLite |
| `main.cpp` `on_exit_app` 在确认框返回后 `QuitModalLoop()` | 改为关闭设置窗的 `EndModal`（例如 `CloseSettingsWindow()`），再 `PostMessage(g_host, WM_CLOSE)`。**禁止**保留「退出任意最内层泵」的全局函数，以免嵌套 Dialog 时关错层 |

不迁：登录窗、主窗、开始菜单。

---

## Tooltip

数据在 `Node`，展示由宿主 `Window` 管。不使用 `PopupHost`（避免 owner/鼠标钩）。

### API

```cpp
Node& tooltip(std::wstring text);
const std::wstring& tooltip() const;

// 供测试：从 hit 沿 parent_ 向上，返回第一个非空 tooltip；都空则 nullptr。
const std::wstring* ResolveTooltipText(const Node* hit);
```

空字符串 = 无提示。YAML：`tooltip: "保存"`（UTF-8 → wide，与现有文本字段相同）。

### 行为

- 延迟：**400ms**（`SetTimer` 在宿主 Window）。换 `hovered_` 节点则重置。
- 解析：对当前 `hovered_` 调 `ResolveTooltipText`；没有文本则不显示、停表。
- HWND：宿主懒创建、隐藏复用、随宿主析构。样式对齐 `CreatePopup`，并加 `WS_EX_TRANSPARENT`：`WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TRANSPARENT`，`WS_POPUP`。不抢焦点、不进任务栏、不抢走宿主 hover（否则提示出现后立刻 `WM_MOUSELEAVE` 闪没）。
- 内容：单行 `Label`（现有 `NO_WRAP`），主题 `surface` 底、`border` 边、`text` 字、`font_size_sm`。最大宽 **320 DIP**：窗口宽 = `min(内容宽, 320)`，超出部分被窗口裁掉。本档不加 ellipsis API。
- 位置：光标下偏 **16 DIP**；夹到光标所在显示器工作区。尺寸由内容 Measure（DIP）再 `PxFromDip`。
- 消失：移出该提示所属节点（解析结果变化或变为空）、按下、滚轮、宿主失活、宿主销毁、节点隐藏、`tooltip` 被清空、打开 Dialog。
- 不做每帧跟随光标。

菜单 `CreatePopup` 窗口也可以有 tooltip（同一套 Window 逻辑）。Dialog 打开期间宿主应隐藏 tooltip。

---

## 测试

### 自动化

**裁剪（`ui_layout_test` 或新 `ui_clip_test`）**

- `Column` / `Row` / `Tile` 构造后 `clip_children()==true`；普通 `Node`/`Absolute` 为 `false`。
- `clip_children(false)` 可关。
- YAML：`Column` 无 `clip` 键仍为 true；`clip: false` 后为 false。
- HitTest：点在父 bounds 外仍为 miss（回归，不改语义）。

不强制截图像素。

**Dialog（新 `dialog_test`，需要可创建 HWND 的环境）**

- `RunModal` 在未 `CreateDialogWindow` 时返回 `IDABORT`。
- `EndModal` 在未 `RunModal` 时只记结果、不崩。
- 若测试进程能 `CreateWindow`：创建后无 `WS_CAPTION`；`PostMessage` 自定义消息里 `EndModal(IDOK)` 再 `RunModal`，返回 `IDOK`；有 owner 时 modal 期间 owner `IsWindowEnabled==FALSE`，返回后为 `TRUE`。
- 无 MessageLoop 时 `RunModal` 返回 `IDABORT`。

无法稳定创建 HWND 则跳过 HWND 用例，保留无窗断言。

**Tooltip**

- `tooltip()` 存取。
- YAML 解析出 wide 文本。
- `ResolveTooltipText`：子空用父；子非空用子；全空 `nullptr`。
- 不测 400ms 真等待，不测 HWND 弹出。

回归：`ui_layout_test` / `theme_test` / `reactive_test` / `dpi_test` 仍过。

### 手测（`ui_gallery` 新页）

- 裁剪：高过 `Column` 的色块，默认被切；旁路 `clip: false` 画出父框。
- Tooltip：按钮悬停约 0.4s 出现，移开消失。
- Dialog：按钮弹出无边框窗，Esc / 关闭按钮结束并回到 gallery。

---

## 错误处理

- `CreateDialogWindow` 失败：false，不改已有 HWND。
- `RunModal` 无泵 / 无 HWND：`IDABORT`。
- owner 在 modal 期间被销毁：解禁时先 `IsWindow`。
- Tooltip `InitLayered` 失败：本轮不显示，不影响宿主。
- clip push 失败：不画孩子也不 pop（与 Canvas 现有「必须成对」一致；若 `Push` 永不失败则按成功路径）。

## 风险

- Column 默认 clip 会切掉略超出 bounds 的焦点环/阴影。需要溢出的实例设 `clip_children(false)`。
- 嵌套 `MessageLoop::Quit` 必须只结束内层；Family Shell 退出设置不能再调用「全局 Quit 最内层」。
- Tooltip layered HWND 的 DIB 尺寸必须跟内容像素一致（P0 popup 同一坑）。
- `CreateDialogWindow` 与 `CreatePopup` 同为 `WS_POPUP`，靠 `dialog_mode_` / `popup_mode_` 区分激活、DPI、layered。
