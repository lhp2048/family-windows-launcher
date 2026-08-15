# AuraLite 阶段二：声明式 UI（`auralite::ui`）Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.
>
> **Spec:** `docs/superpowers/specs/2026-08-15-auralite-phase2-declarative-ui-design.md`（Approved）  
> **Repo root for code:** `family_win_desktop/3rd-party/AuraLite`（git：`master`）

**Goal:** 在 `master` 上落地全新 `auralite::ui` 控件树 + YAML/C++ 双轨声明式 API，新 Demo 零依赖 `view::`，渲染仅用 `auralite::Canvas`。

**Architecture:** `ViewFactory` / `dsl::*` → `ui::Node` 树（Column/Row + widgets）→ `ui::Window`（HWND/DPI/消息/焦点）→ 每帧 `Canvas::BeginDraw` → 根 `Paint` → `EndDraw`。老 `view_framework` / `test_view` 并行保留，不链入 declarative Demo。

**Tech Stack:** C++20；CMake；Direct2D/DirectWrite/WIC（已有 `auralite_d2d`）；yaml-cpp ≥ 0.7.0（FetchContent）；Win32 + `imm32`（IME）。

## Global Constraints

- 分支：只在 AuraLite **`master`** 开发；**不**把阶段二合入 `1.x` / `2.x`（`2.x` 为 Views+D2D 冻结线）
- 新 Demo **禁止**链接 `AuraLite.UI` / `view::`；仅链 `auralite_ui` + `auralite_d2d`（+ yaml-cpp）
- 渲染：**仅** `auralite::Canvas`；禁止 GDI+；禁止为规避问题嵌入系统 Edit HWND
- Native 宿主（`Native*`）：阶段二明确不做
- ContextMenu：允许 `TrackPopupMenu`（系统菜单例外），API 挂在新 Node 上
- YAML：UTF-8；UI 字符串宽字符；Mini 子集见 Spec §3.4
- 产物目录：`bin|lib/<Platform>/<Config>/`（与现有一致）
- 验收：`login_demo` 双轨一致 + `ui_gallery` 铺齐 Spec §4 必达控件可交互清单
- 工作目录执行 git/cmake 时：`cd family_win_desktop/3rd-party/AuraLite`

---

## File Map（新建为主）

| 路径 | 职责 |
|------|------|
| `auralite/ui/types.h` | `RectF` 别名或 `ui::Rect`、`Color`、事件枚举 |
| `auralite/ui/node.h` / `node.cpp` | 树节点：bounds、children、hit-test、measure/layout、paint、事件虚函数 |
| `auralite/ui/window.h` / `window.cpp` | HWND、DPI、Canvas、根 Node、消息→事件、焦点、IME 转发、Invalidate |
| `auralite/ui/application.h` / `application.cpp` | 可选消息循环 / DPI 启用 |
| `auralite/ui/column.h` / `row.h` + `.cpp` | 垂直/水平布局 |
| `auralite/ui/label.h` / `button.h` / `image_view.h` / `image_button.h` + `.cpp` | 基础展示/点击 |
| `auralite/ui/text_field.h` / `text_field.cpp` | 单行编辑、选区、密码、快捷键、IME composition |
| `auralite/ui/checkbox.h` / `radio.h` / `switch_control.h` + `.cpp` | 选择类（Radio 同 group 互斥） |
| `auralite/ui/scroll_view.h` / `list_view.h` + `.cpp` | 滚动与列表单选 |
| `auralite/ui/split_view.h` / `context_menu.h` + `.cpp` | 水平分割拖拽；菜单模型 + TrackPopupMenu |
| `auralite/ui/factory.h` / `factory.cpp` | 类型注册表 + 属性注入 |
| `auralite/ui/yaml_loader.h` / `yaml_loader.cpp` | Mini YAML → Node（yaml-cpp） |
| `auralite/ui/dsl.h` | 头文件链式构造器 |
| `auralite/canvas.h` / `canvas_d2d.cpp` | 按需扩展：椭圆/裁剪/线等（新 UI 不够再用） |
| `CMakeLists.txt` | `auralite_ui`、yaml-cpp FetchContent、`login_demo`、`ui_gallery` |
| `examples/login/*` | YAML + fluent 登录窗 |
| `examples/ui_gallery/*` | 全控件画廊 |
| `README.md` | 阶段二入口、YAML 子集、与 Views/`2.x` 关系 |

---

### Task 1: Node + Window + Canvas 帧循环

**Files:**
- Create: `auralite/ui/types.h`
- Create: `auralite/ui/node.h`, `auralite/ui/node.cpp`
- Create: `auralite/ui/window.h`, `auralite/ui/window.cpp`
- Create: `auralite/ui/application.h`, `auralite/ui/application.cpp`
- Create: `examples/ui_smoke/main.cpp`（临时冒烟，Task 9 可保留或并入 gallery）
- Modify: `CMakeLists.txt` — 增加 `auralite_ui` + `ui_smoke`

**Interfaces:**
- Consumes: `auralite::Canvas`（`Init`/`BeginDraw`/`EndDraw`/`Clear`/`FillRect`/`DrawText`）
- Produces:
  - `class Node`：`AddChild(std::unique_ptr<Node>)`；`virtual void Measure(...)`；`virtual void Layout(RectF)`；`virtual void Paint(Canvas&)`；`virtual Node* HitTest(float x, float y)`；鼠标/键虚函数默认空
  - `class Window`：`bool Create(const wchar_t* title, int w, int h)`；`void SetRoot(std::unique_ptr<Node>)`；`void Invalidate()`；`HWND hwnd() const`
  - `Application::EnableDpiAwareness()`；`Application::Run()` 消息循环

- [ ] **Step 1: 定义 `types.h` + `Node` 骨架**

```cpp
// auralite/ui/types.h
#pragma once
#include "auralite/canvas.h"
namespace auralite::ui {
using RectF = auralite::RectF;
using ColorF = auralite::ColorF;
enum class MouseButton { Left, Right, Middle };
struct MouseEvent { float x, y; MouseButton button; int wheel_delta; };
struct KeyEvent { UINT vk; bool down; bool ctrl; bool shift; bool alt; };
}
```

```cpp
// node.h 要点
class Node {
 public:
  virtual ~Node() = default;
  void AddChild(std::unique_ptr<Node> child);
  const std::vector<std::unique_ptr<Node>>& children() const;
  RectF bounds() const;
  void set_bounds(const RectF& r);
  virtual SizeF Measure(float max_w, float max_h);
  virtual void Layout(const RectF& final_rect);
  virtual void Paint(auralite::Canvas& canvas);
  virtual Node* HitTest(float x, float y);
  virtual void OnMouseDown(const MouseEvent&) {}
  // ... OnMouseUp/Move/Wheel, OnKey, OnFocus/Blur
 protected:
  RectF bounds_{};
  std::vector<std::unique_ptr<Node>> children_;
  Node* parent_ = nullptr;
};
```

- [ ] **Step 2: 实现 `Window`：注册窗口类、持有 Canvas、WM_PAINT/SIZE/DESTROY、鼠标消息转 HitTest**

`WM_PAINT` / `WM_DISPLAYCHANGE`：`BeginDraw` → `Clear` → `root_->Layout(client)`（或仅在 size 变化 Layout）→ `root_->Paint` → `EndDraw`；device lost 时 `Init` 重试。

- [ ] **Step 3: CMake 加入 `auralite_ui` 与 `ui_smoke`**

```cmake
add_library(auralite_ui STATIC
  auralite/ui/node.cpp
  auralite/ui/window.cpp
  auralite/ui/application.cpp
)
add_library(AuraLite::UINext ALIAS auralite_ui)
target_link_libraries(auralite_ui PUBLIC AuraLite::D2D)
target_compile_features(auralite_ui PUBLIC cxx_std_20)
# + imm32 later; Task 1 先 user32 gdi32

add_executable(ui_smoke WIN32 examples/ui_smoke/main.cpp)
target_link_libraries(ui_smoke PRIVATE AuraLite::UINext)
```

`ui_smoke`：一个自定义 `Node` 子类画色块+文字「ui smoke」，确认窗口可开、可缩放重绘。

- [ ] **Step 4: 配置并编译冒烟**

```bash
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Debug --target ui_smoke
```

Expected: 成功；运行 `bin/x64/Debug/ui_smoke.exe` 可见窗口与文字。

- [ ] **Step 5: Commit**

```bash
git add auralite/ui examples/ui_smoke CMakeLists.txt
git commit -m "feat(ui): add Node/Window frame loop and ui_smoke demo"
```

---

### Task 2: Column / Row 布局

**Files:**
- Create: `auralite/ui/column.h`, `auralite/ui/column.cpp`
- Create: `auralite/ui/row.h`, `auralite/ui/row.cpp`
- Modify: `CMakeLists.txt`；`examples/ui_smoke/main.cpp` 改用 Column+色块子节点验证 spacing/padding

**Interfaces:**
- Consumes: `Node::Measure` / `Layout` / `AddChild`
- Produces:
  - `Column` / `Row`：`padding(float)` 或四边；`spacing(float)`；按主轴依次摆放子节点；交叉轴默认 stretch 或 start（选 **stretch 宽/高** 简化）
  - Measure：主轴 = 子尺寸之和 + spacing + padding；交叉轴 = max(子) + padding

- [ ] **Step 1: 实现 Column（垂直）与 Row（水平）Measure/Layout**

伪代码（Column）：

```cpp
SizeF Column::Measure(float max_w, float max_h) {
  float inner_w = max_w - pad_l_ - pad_r_;
  float y = 0, max_child_w = 0;
  for (size_t i = 0; i < children_.size(); ++i) {
    auto s = children_[i]->Measure(inner_w, /*remaining*/ max_h);
    max_child_w = std::max(max_child_w, s.w);
    y += s.h + (i + 1 < children_.size() ? spacing_ : 0);
  }
  return {max_child_w + pad_l_ + pad_r_, y + pad_t_ + pad_b_};
}
```

- [ ] **Step 2: ui_smoke 用 Column 放 3 个色块，目视 spacing/padding**

- [ ] **Step 3: Build `ui_smoke` 通过并 Commit**

```bash
git commit -m "feat(ui): add Column and Row layout containers"
```

---

### Task 3: Label / Button / ImageView / ImageButton

**Files:**
- Create: `label.*`, `button.*`, `image_view.*`, `image_button.*` under `auralite/ui/`
- Modify: CMake；ui_smoke 或开始搭 `examples/ui_gallery` 雏形显示四者

**Interfaces:**
- Consumes: `Canvas::DrawText` / `DrawImage` / `FillRoundedRect`；`auralite::Image`
- Produces:
  - `Label`：`text`/`font_size`/`color`/`align`（left/center/right）
  - `Button`：`text`、可选 icon、`on_click(std::function<void()>)`；pressed/hover 态自绘
  - `ImageView`：`SetImage` / `LoadFromFile`
  - `ImageButton`：图 + click（或 Button 带 icon 共用实现）

- [ ] **Step 1: 实现 Label + Button（含 hover/press 与 hit）**
- [ ] **Step 2: 实现 ImageView + ImageButton（可用 d2d_demo 棋盘生成像素或小 PNG）**
- [ ] **Step 3: 冒烟点击 Button 弹 MessageBox 或改 Label 文本**
- [ ] **Step 4: Commit**

```bash
git commit -m "feat(ui): add Label, Button, ImageView, ImageButton"
```

---

### Task 4: TextField（ASCII→IME）+ 焦点 + 快捷键

**Files:**
- Create: `auralite/ui/text_field.h`, `auralite/ui/text_field.cpp`
- Create: `auralite/ui/focus_controller.h`（可放进 `window.cpp` 若更简单）
- Modify: `window.cpp` — Tab 遍历、按键/字符派发、`WM_IME_*` / Imm*
- Modify: CMake `target_link_libraries(auralite_ui PUBLIC ... imm32)`
- Extend Canvas if needed: 插入符竖线 `FillRect` 即可

**Interfaces:**
- Consumes: Window 焦点 API；IME 消息
- Produces:
  - `TextField`：`text()` / `set_text`；`placeholder`；`password`；选区 `[sel_start, sel_end)`；caret
  - 快捷键：Ctrl+A/C/X/V（密码：禁止复制明文到剪贴板）
  - 里程碑 A：ASCII/`WM_CHAR` 可编辑；里程碑 B：IME composition 下划线/提交

- [ ] **Step 1: Window 焦点 — `SetFocusNode` / Tab 在可聚焦控件间循环（先 Button+TextField）**
- [ ] **Step 2: TextField ASCII 编辑 + 选区绘制 + 密码 `•`**
- [ ] **Step 3: 剪贴板快捷键**
- [ ] **Step 4: IME — `ImmGetCompositionString` composition/result；composition 期间绘制临时串**
- [ ] **Step 5: 冒烟：输入中文 + 密码框；Commit**

```bash
git commit -m "feat(ui): add TextField with focus, shortcuts, and IME"
```

---

### Task 5: Checkbox / Radio / Switch

**Files:**
- Create: `checkbox.*`, `radio.*`, `switch_control.h`（避免与 C++ 关键字 `switch` 冲突；类名仍可为 `Switch`）+ `.cpp`
- Modify: CMake；gallery/smoke

**Interfaces:**
- Produces:
  - `Checkbox`：`checked` / `on_changed`
  - `Radio`：`group_id` 字符串或 int；同父树内同 group 互斥
  - `Switch`：开关滑块动画可选（阶段二可不做动画，瞬时切换即可）

- [ ] **Step 1: 实现三控件自绘 + 点击切换**
- [ ] **Step 2: Radio group 互斥单测式冒烟（点 A 则 B 灭）**
- [ ] **Step 3: Commit**

```bash
git commit -m "feat(ui): add Checkbox, Radio, and Switch"
```

若 Canvas 缺椭圆：在本 Task 前扩 `Canvas::FillEllipse` / `DrawEllipse`。

---

### Task 6: ScrollView / ListView

**Files:**
- Create: `scroll_view.*`, `list_view.*`
- Modify: `window.cpp` 滚轮：从命中节点向上找第一个可滚动祖先（对齐阶段一经验）

**Interfaces:**
- Produces:
  - `ScrollView`：单 child 内容区；`scroll_offset`；纵向；细滚动条；`OnMouseWheel`
  - `ListView`：`items` 字符串列表；单选高亮；可作 ScrollView 子内容或自带滚动（优先：**ListView 内容放进 ScrollView**）

- [ ] **Step 1: ScrollView 裁剪绘制（Canvas 需 `PushAxisAlignedClip`/`Pop`；没有则扩展 Canvas）**
- [ ] **Step 2: 滚轮命中链 + 滚动条拖拽（拖拽可第二步；至少滚轮可用）**
- [ ] **Step 3: ListView 单选 + 与 ScrollView 组合冒烟**
- [ ] **Step 4: Commit**

```bash
git commit -m "feat(ui): add ScrollView and ListView"
```

---

### Task 7: SplitView / ContextMenu

**Files:**
- Create: `split_view.*`, `context_menu.*`
- Modify: Window 右键 → 命中节点 `OnContextMenu` → `ContextMenu::Show`

**Interfaces:**
- Produces:
  - `SplitView`：左右（或上下先做**水平**）两 child；拖拽分隔条改比例
  - `ContextMenu`：`AddItem(id, label)` / `AddSeparator`；`Show(HWND, pt)` 内部 `TrackPopupMenu`；命令回调 `on_command(id)`

- [ ] **Step 1: SplitView 拖拽**
- [ ] **Step 2: ContextMenu + 右键冒烟**
- [ ] **Step 3: Commit**

```bash
git commit -m "feat(ui): add SplitView and ContextMenu"
```

---

### Task 8: ViewFactory + yaml-cpp + DSL

**Files:**
- Create: `factory.h/cpp`, `yaml_loader.h/cpp`, `dsl.h`
- Modify: `CMakeLists.txt` — FetchContent yaml-cpp 0.8.0（或 0.7.0+ 锁定 tag）

**Interfaces:**
- Produces:
  - `ViewFactory::Register(type, builder)`；`CreateFromYaml(path|string, HandlerMap)`
  - HandlerMap：`std::unordered_map<std::string, std::function<void()>>` 解析 `on_click: name`
  - `dsl::Column()` 等返回 builder，`.padding().child(...).Build()` → `unique_ptr<Node>`
  - YAML 与 DSL 对同一登录树：根类型、子顺序、关键属性一致（可用 debug dump 比树）

CMake 片段：

```cmake
include(FetchContent)
FetchContent_Declare(yaml-cpp
  GIT_REPOSITORY https://github.com/jbeder/yaml-cpp.git
  GIT_TAG 0.8.0
)
set(YAML_CPP_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(YAML_CPP_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(yaml-cpp)
target_link_libraries(auralite_ui PUBLIC yaml-cpp)
```

- [ ] **Step 1: FetchContent + 空 factory 编译**
- [ ] **Step 2: 注册 Column/Row/Label/Button/TextField/... 全必达类型**
- [ ] **Step 3: `dsl.h` 链式 API**
- [ ] **Step 4: 小 YAML 加载冒烟（与 DSL 树 dump 对比）**
- [ ] **Step 5: Commit**

```bash
git commit -m "feat(ui): add ViewFactory, YAML loader, and fluent DSL"
```

---

### Task 9: login + ui_gallery Demo + README

**Files:**
- Create: `examples/login/main.cpp`, `examples/login/login_window.yaml`, `examples/login/login_fluent.cpp`（或同文件 `#if`）
- Create: `examples/ui_gallery/main.cpp`, `examples/ui_gallery/gallery.yaml`
- Modify: `CMakeLists.txt` — `login_demo` / `ui_gallery`；可选保留 `ui_smoke`
- Modify: `README.md` — 阶段二入口、YAML 子集、与 `1.x`/`2.x`/Views 关系
- Modify: Spec 状态可注「Implemented」由实施者在完成后改

**验收清单（ui_gallery 必须可点可用）：**  
Label、TextField（密码+IME）、Checkbox、Radio、Switch、ImageView、ImageButton、Button、ScrollView、ListView、SplitView、ContextMenu、Column/Row。

- [ ] **Step 1: login_demo — YAML 与 fluent 各一入口（命令行参数或两个 target）**
- [ ] **Step 2: ui_gallery 铺齐控件**
- [ ] **Step 3: README 更新**
- [ ] **Step 4: 全目标 Debug 编译**

```bash
cmake --build build --config Debug --target login_demo ui_gallery auralite_ui
```

- [ ] **Step 5: Commit + 推送 master（需用户授权 push 时再推）**

```bash
git commit -m "feat(ui): add login and ui_gallery demos; document Phase 2"
```

---

## Spec Coverage（自检）

| Spec 项 | Task |
|---------|------|
| Node/Window/Canvas 帧循环 | 1 |
| Column/Row | 2 |
| Label/Button/Image* | 3 |
| TextField+焦点+快捷键+IME | 4 |
| Checkbox/Radio/Switch | 5 |
| ScrollView/ListView | 6 |
| SplitView/ContextMenu | 7 |
| ViewFactory+yaml+DSL | 8 |
| login + ui_gallery + README | 9 |
| 零 view:: / 仅 Canvas | Global + CMake |
| Native 不做 / 动画不做 | 不纳入 Task |
| 阶段三/四 | 不做 |

## Placeholder / 类型一致性

- 类名：`Switch` 控件文件用 `switch_control.*`，类型名 `auralite::ui::Switch`
- 一律 `auralite::ui`；DSL 在 `auralite::ui::dsl`
- CMake 目标名：`auralite_ui`；别名 `AuraLite::UINext`（避免与 legacy `AuraLite::UI` 冲突）
