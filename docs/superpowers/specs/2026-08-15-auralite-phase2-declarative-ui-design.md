# AuraLite 阶段二设计：声明式 UI（架构一步到位）

**Date:** 2026-08-15  
**Status:** Implemented — 2026-08-15（`auralite::ui` + YAML/DSL 双轨 + `login_demo` / `ui_gallery`）  
**Branch:** `master`（阶段一完成态已冻结为 `2.x`；本阶段只在 `master` 推进）  
**Depends on:** 阶段一 D2D（`auralite::Canvas` / DirectWrite / WIC）已完成  

## 1. 目标与原则

**目标：** 在 `master` 上建立 **全新** `auralite::ui` 控件树与声明式双轨（YAML + C++ 链式），**不**把老 `view::` / Chromium Views 当作声明式底层。

**原则（用户确认）：**
- **架构一步到位**：纯 B，不做「YAML 外壳 + view:: 内核」融合体。
- **对齐现有 `test_view` 全控件面**：行为与能力对齐，不是像素级抄 UI。
- **中间有问题就解决**：输入法、焦点、滚动命中、选区等不靠嵌 HWND / 回退老 Views 规避。
- 老 `view_framework` / `test_view`：**并行保留**（对照与 `1.x`），新 Demo **零依赖** `view::`。

**非目标（阶段二不做，留给三/四）：**
- C++20 协程 / 响应式绑定（阶段三）
- YAML 热重载、调试面板（阶段四）
- Family Shell 业务迁到新 UI（另开迁移窗口）

---

## 2. 完成定义

同时满足：

1. **新库可编：** CMake 目标 `auralite_ui`（或并入现有产物策略）+ Demo exe。  
2. **声明式双轨：** 同一登录窗与同一「全控件画廊」可用 YAML 与 C++ 链式构建，树结构一致。  
3. **控件面齐：** 下表「必达」全部在新树上可交互、可声明。  
4. **渲染：** 仅 `auralite::Canvas`（D2D）；无 GDI+；无 `view::` 链接进新 Demo。  
5. **文档：** README 标明阶段二入口、Mini YAML 子集、与老 Views 的关系。

---

## 3. 架构

```
YAML / C++ fluent
        │
        ▼
  ViewFactory（注册表 + 属性注入）
        │
        ▼
  auralite::ui::Node 树
   ├─ layout: Column / Row (+ padding, spacing)
   ├─ widgets: 见 §4
   └─ Window / Application（HWND + 消息 + Canvas）
        │
        ▼
  auralite::Canvas（阶段一已有）
```

### 3.1 核心类型（建议命名）

| 类型 | 职责 |
|------|------|
| `ui::Node` | 树节点：bounds、child、hit-test、paint、measure/layout |
| `ui::Window` | HWND、DPI、消息分发、拥有根 Node 与 Canvas |
| `ui::Application` | 可选：消息循环封装 |
| `ui::Column` / `ui::Row` | 垂直/水平布局容器 |
| `ui::ViewFactory` | `CreateFromYaml` / 注册 `type → builder` |
| `ui::dsl::*` | 链式构造器（如 `Button().text(L"...").on_click(...)`） |

### 3.2 输入与焦点（必须正面做）

- 鼠标：按下/移动/释放/滚轮 → 命中链；滚轮优先命中鼠标下可滚动祖先（对齐阶段一 Scroll 修复经验）。  
- 键盘：焦点节点收键；Tab 焦点遍历（阶段二至少覆盖 TextField / Button / Checkbox / Radio / Switch / List）。  
- 文本：`TextField` 自绘插入符与选区；IME 通过 `Imm*` / `WM_IME_*` **在新 Window 上实现**，不嵌系统 Edit。  
- 菜单：可先用 Win32 `TrackPopupMenu`（与阶段一相同「系统菜单例外」），但挂接在新 Node 的 context-menu API 上，不经过 `view::`。

### 3.3 与 `auralite::Canvas` 的关系

- `Window` 持有 `Canvas`，每帧 `BeginDraw` → 根节点 `Paint` → `EndDraw`。  
- 扩展 Canvas 能力若不够（圆角已有、椭圆等）：优先扩 `auralite::Canvas`，保持新 UI 只依赖这一套。  
- **不**链接 `AuraLite.UI`（`view_framework`）进 declarative Demo。

### 3.4 yaml-cpp

- CMake `FetchContent` 或 vendoring 锁定 **0.7.0+**。  
- Mini YAML 子集：2 空格缩进；`key: value`；节点类型名为 key（如 `Column:` / `Button:`）；支持子节点列表；`on_click: handler_name` 字符串映射到 Demo 注册表。

---

## 4. 控件面（对齐 `test_view`）

| 能力 | test_view 对应 | 阶段二 `auralite::ui` 必达 |
|------|----------------|---------------------------|
| 标签 | `Label` | `Label`：text / font / color / align |
| 单行输入 | `Textfield` | `TextField`：编辑、选区、密码、常用快捷键（全选/复制剪切粘贴，密码不复制明文） |
| 勾选 | `Checkbox` | `Checkbox` |
| 单选 | `RadioButton` | `Radio`：同 group 互斥 |
| 开关 | `Switch` | `Switch` |
| 图片 | `ImageView` | `ImageView`：WIC 加载 / 资源位图 |
| 图钮 | `ImageButton` | `ImageButton` 或 `Button` 带 icon |
| 文本钮 | `TextButton` | `Button`：text、align、icon、click |
| 滚动 | `ScrollView` | `ScrollView`：纵向、滚轮、细滚动条 |
| 列表 | `ListView` | `ListView`：单选高亮，可置于 ScrollView |
| 分割 | `SingleSplitView` | `SplitView`：水平分割拖拽 |
| 菜单 | `MenuModel` / 右键 | `ContextMenu`：命令/分隔；系统弹出可接受 |
| 布局 | `BoxLayout` / `GridLayout` | **一等公民** `Column` / `Row`；画廊可用嵌套 Column/Row 达到 test_view 信息密度（不必 1:1 复刻 GridLayout） |
| 动画钮 | `BoundsAnimator` 示例 | **可选**：阶段二可不做动画 Demo；若做，用简单 bounds 插值，不引入整套 animation 框架 |
| Native 宿主 | `Native*` | **明确不做**（与「不规避」不冲突：目标是自绘 UI，不是嵌 HWND） |

**画廊 Demo：** `examples/ui_gallery`（或 `declarative_gallery`）用 YAML **或** 链式铺齐上表必达控件，作为「对齐 test_view 控件面」的验收窗。  
**登录 Demo：** `examples/login`：`login_window.yaml` + 链式等价实现。

---

## 5. 双轨 API 草图

### 5.1 YAML（示意）

```yaml
Window:
  title: "Login"
  width: 420
  height: 320
  child:
    Column:
      padding: 24
      spacing: 12
      children:
        - Label: { text: "Smart Family", font_size: 20 }
        - TextField: { id: user, placeholder: "账号" }
        - TextField: { id: pass, password: true, placeholder: "密码" }
        - Button: { text: "登录", on_click: handle_login }
```

### 5.2 C++ 链式（示意）

```cpp
using namespace auralite::ui::dsl;
auto root =
  Column().padding(24).spacing(12)
    .child(Label().text(L"Smart Family").font_size(20))
    .child(TextField().id("user").placeholder(L"账号"))
    .child(TextField().id("pass").password(true).placeholder(L"密码"))
    .child(Button().text(L"登录").on_click(handle_login));
```

两者经 `ViewFactory` 生成 **同一形状** 的 Node 树（类型、父子、关键属性一致；回调经名或函数对象绑定）。

---

## 6. 工程与目录

```
auralite/
  canvas.h / canvas_d2d.cpp      # 已有；按需扩展
  ui/
    node.h / window.h
    column.h / row.h
    label.h / text_field.h / button.h / ...
    factory.h / yaml_loader.h
    dsl.h
examples/
  login/          # YAML + fluent
  ui_gallery/     # 全控件面
3rd-party/yaml-cpp/ 或 FetchContent
```

CMake：
- `auralite_d2d`（已有）
- `auralite_ui`（新）依赖 D2D + yaml-cpp  
- `login_demo` / `ui_gallery`  
- 继续可选编译 legacy `AuraLite.*`（默认 ON，互不影响）

C++ 标准：新 UI 模块 **C++20**。

---

## 7. 风险（直面，不规避）

| 风险 | 应对 |
|------|------|
| TextField + IME 工作量大 | 列入阶段二必达；分里程碑：先 ASCII 编辑，再 IME composition |
| 全控件面工期长 | 按依赖排序交付：Node/Window → Column/Row → Label/Button → TextField → 选择类 → Scroll/List → Split/Menu → 双轨 Demo |
| 与 test_view 行为差异争议 | 以「可发现的交互清单」验收，不要求像素一致 |
| yaml-cpp / 编码 | UTF-8 源；宽字符 UI 字符串；YAML 文件 UTF-8 |

---

## 8. 里程碑（实施 plan 将拆成 Task）

1. Node + Window + Canvas 帧循环  
2. Column / Row  
3. Label / Button / ImageView / ImageButton  
4. TextField（含密码）+ 焦点 + 基础快捷键；IME 跟进  
5. Checkbox / Radio / Switch  
6. ScrollView / ListView  
7. SplitView / ContextMenu  
8. ViewFactory + yaml-cpp + 链式 DSL  
9. `login` + `ui_gallery` Demo；README  

---

## 9. 审阅要点（请你确认）

1. 是否同意 **纯 B、零 `view::` 依赖进新 Demo**？  
2. 是否同意控件面以 §4 表为准（含 Split/Menu，不含 Native/动画必达）？  
3. 是否同意双 Demo：`login` + `ui_gallery`？  
4. 有无必须追加/删减的控件？

确认后进入：`writing-plans` → 阶段二实施 plan → Subagent-Driven 落地。
