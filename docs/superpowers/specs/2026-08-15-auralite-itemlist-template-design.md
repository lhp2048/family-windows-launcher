# AuraLite：ItemList 行模板 + on_bind_item 设计

**Date:** 2026-08-15  
**Status:** Implemented — 2026-08-15  
**Branch:** AuraLite `master`（`auralite::ui`）

## 1. 目标

在现有 **轻量虚拟化 `ItemList`** 上增加：

- YAML / 代码提供 **共享行布局模板**（自带控件树：`Row`/`Label`/`ProgressBar`/`Button`…）
- 运行时用 **可见行实例池** 回收，滚动时回调 **`on_bind_item(index, row_root)`** 填数据
- **保留** `on_paint_item` / 每项 `paint` 完全自绘能力

## 2. 非目标

- 每行不同控件结构
- YAML 写死业务数据当唯一数据源
- 全量 N 棵子树常驻内存

## 3. YAML

```yaml
ItemList:
  row_height: 40
  height: 160
  count: 100
  item_template:
    Row:
      spacing: 8
      children:
        - Label: { name: title, width: 120 }
        - ProgressBar: { name: progress, weight: 1, height: 8 }
        - Button: { name: action, text: "详情", width: 64 }
```

- `item_template`：单键类型节点（与其它 YAML 子树相同）
- `name`：绑定用标识（`Node::name` / `FindByName`）

## 4. 运行时

- `item_template_factory`：`std::function<std::unique_ptr<Node>()>`，每次新建一棵行根
- 池大小 ≈ 可视行 + overscan；槽位不挂到 `ItemList::children_`（避免污染树与全量 Paint）
- 可见 index 变化 → `on_bind_item` → Measure/Layout 到行矩形 → Paint
- `HitTest`：行内 `focusable` 控件优先（Button 等可点）；否则命中列表本身（选中行）
- 无模板时行为与现版一致（自绘可视行）

## 5. API

```cpp
using BindItemFn = std::function<void(int index, Node& row_root,
                                      const ItemListRowState& state)>;
ItemList& item_template_factory(std::function<std::unique_ptr<Node>()> fn);
ItemList& on_bind_item(BindItemFn fn);
void InvalidateBinds();
void set_item_count(int n);
bool RemoveItem(int index);
Node& set_name(std::string name);
Node* FindByName(const std::string& name);  // 深度优先，含自身
```

交互：HitTest 始终命中 `ItemList`（焦点/滚轮留在列表）；行内控件事件由列表转发；槽根 `set_event_parent(list)`。

混用：有模板则优先画模板行；该项若带专用 `paint` 则该行仍自绘。

## 6. 验收

- Gallery：YAML `item_template` + 代码 `on_bind_item` 填充 title/progress
- 滚动只维护少量行实例；按钮可点；行可选中
- 无模板时原自绘 demo 仍可用（或改为模板 demo 为主）
