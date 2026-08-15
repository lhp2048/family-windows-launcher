# AuraLite：VirtualList（虚拟列表）设计

**Date:** 2026-08-15  
**Status:** Implemented — 2026-08-15  
**Branch:** AuraLite `master`（`auralite::ui`）

## 1. 目标

新增控件 **`VirtualList`**（独立于现有 `ListView`）：

- 只绘制可视行（+ 少量 overscan），数据量可达 10⁴～10⁶ 量级而不按 N 分配行 Node / 全量字符串缓存。
- **方案 1+2**：内置若干 item **模板类型** + **`on_paint_item` 绘制委托**（自定义逃生口）。
- **自带纵向滚动**（滚轮 + 滚动条），不依赖外层 `ScrollView` 把 content 撑到 `N × rowH`。

**非目标（本版不做）：**

- 每行复用子 `Node` 池（ViewHolder / 方案 3）
- 任意连续可变行高（仅「类型 → 固定行高」）
- 横向虚拟化、多列、拖拽重排
- 替换 Combo 下拉（Combo 继续用小数据 `ListView`）

## 2. 与 ListView / ScrollView 关系

| | `ListView` | `VirtualList` |
|--|--|--|
| 数据 | 内置 `vector` | 回调取数 / 外部 count |
| 滚动 | 外挂 `ScrollView` | **内置** |
| Item | 纯文本 + 可选勾选 | 模板类型 + 可选自定义 Paint |
| 用途 | Combo、小列表 | 大数据 / 异构行 |

## 3. Item 模型

```cpp
enum class VirtualListItemKind {
  Text,       // 单行标题
  IconText,   // 左图标位 + 标题（图标由委托或占位色块）
  TwoLine,    // 标题 + 副标题
  Checkable,  // 勾选 + 标题
  Custom,     // 必须走 on_paint_item
};
```

### 数据回调（按需拉取，不强制拷贝全表）

```cpp
using ItemCountFn = std::function<int()>;
using ItemKindFn  = std::function<VirtualListItemKind(int index)>;
using ItemTextFn  = std::function<std::wstring(int index)>;      // primary
using ItemSubTextFn = std::function<std::wstring(int index)>;    // TwoLine
using ItemCheckedFn = std::function<bool(int index)>;           // Checkable 读
using ItemCheckSetFn = std::function<void(int index, bool)>;    // Checkable 写
```

- `item_count` **必填**。
- `item_kind` 缺省 → 全 `Text`。
- `item_text` 对 Text / IconText / TwoLine / Checkable 必填（Custom 可选）。
- Custom 行：**忽略**内置绘制，只调 `on_paint_item`。

### 绘制委托（方案 2）

```cpp
struct VirtualListItemState {
  int index;
  bool selected;
  bool hovered;
  bool focused_row;  // 键盘焦点行
  bool checked;      // Checkable 时
};

using PaintItemFn = std::function<void(
    auralite::Canvas& canvas,
    const RectF& row,
    const VirtualListItemState& state)>;
```

规则：

1. 若 `kind == Custom` → **必须**有 `on_paint_item`，否则画占位「Custom」。
2. 若提供了 `on_paint_item` 且 kind ≠ Custom → **先画内置模板，再调用委托**（便于叠徽标）；若需完全覆盖，用 `Custom`。
3. （可选后续）`paint_replaces_default` 开关——本版不增加，避免 API 膨胀。

## 4. 行高

```cpp
VirtualList& row_height(VirtualListItemKind kind, float h);
float row_height(VirtualListItemKind kind) const;
```

默认（可调）：

| Kind | 默认高 |
|------|--------|
| Text / Checkable | 28 |
| IconText | 36 |
| TwoLine | 48 |
| Custom | 40 |

前缀和：滚动时用 `Y(i) = sum(row_height(kind(j))) for j<i`。  
本版 **允许不同类型不同高**，但同一类型内固定；为性能可缓存 `prefix_y_[i]`，在 `InvalidateData()` / count 变化时重建。

`Measure`：控件自身高度为 viewport（`fill` / `fixed`），**不是** content 总高。

## 5. 虚拟化与滚动

- `content_h_ = Y(count)`（前缀和末项）。
- `scroll_y_` ∈ `[0, max(0, content_h - view_h)]`。
- 可见区间：二分或线性扫 `first..last` 使得行与 `[scroll_y, scroll_y+view_h]` 相交；`overscan` 默认 2 行。
- `Paint`：clip 到 bounds，只画可见行。
- `HitTest` / 鼠标：`IndexAtY(y + scroll_y)`。
- 滚轮、滚动条拇指：对齐现有 `ScrollView` 手感（可抽私有辅助，不必继承）。

`EnsureVisible(index)`：键盘选中时调整 `scroll_y`。

## 6. 交互

- 单选：`selected_index` / `on_selection_changed`（与 ListView 同语义）。
- Checkable：点勾选框切换；点行可选中；`on_check_changed`。
- 键盘：↑↓ Home/End、Enter 提交选中；Space 切换 Checkable。
- `set_focusable(true)`。

## 7. 声明式

- **DSL / C++**：主路径（回调无法进 YAML）。
- **YAML（可选薄封装）**：仅 demo 用固定 `count` + 生成 Text 项；复杂绑定仍走 fluent。

Gallery：一侧 `ListView` 对照，一侧 `VirtualList` 绑 50_000 项（混 Text / TwoLine / Checkable + 少量 Custom）。

## 8. 文件

| 文件 | 职责 |
|------|------|
| `auralite/ui/virtual_list.h/.cpp` | 控件 |
| `dsl.h` / `factory.cpp`（薄） | 注册 |
| `CMakeLists.txt` | 编进 `auralite_ui` |
| `examples/ui_gallery` | Demo |
| `README.md` | 一行说明 |

## 9. 验收

- [ ] 5万+ 项滚动流畅，内存不随 N 线性存行 Node
- [ ] 四种内置 kind 外观可辨
- [ ] Custom + `on_paint_item` 可画自定义行
- [ ] 选中 / 勾选 / 键盘 / EnsureVisible 正确
- [ ] 与外层 ScrollView 嵌套时：VirtualList `WantsMouseWheel` 优先吃滚轮（已有命中链）

## 10. 工作量

约 **2～3 天**（含 gallery + 前缀和缓存 + 滚动条）。
