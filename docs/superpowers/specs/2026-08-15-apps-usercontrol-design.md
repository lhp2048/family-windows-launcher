# Apps 窗控件化 + UserControl 设计

**日期:** 2026-08-15  
**状态:** 已定稿（用户确认「开始」）

## 目标

- AuraLite 新增基础控件 **`UserControl`**：`Node` 子类，默认占满可用空间，不内置业务绘制。
- Family Shell 应用窗：顶栏用 `Row` + `Button` + `Label`；内容区用 `UserControl` 子类自绘**自适应图标网格**。

## UserControl

| 项 | 约定 |
|----|------|
| 基类 | `auralite::ui::Node` |
| 默认布局 | `fill_width` + `fill_height` |
| 绘制 | 可选 `on_paint(Canvas&, RectF bounds)`；也可子类 override `Paint` |
| 输入 | 可选 `on_mouse_*` / `on_key`；子类仍可 override |
| 滚轮 | `wants_mouse_wheel(bool)` → `WantsMouseWheel()` |
| 非目标 | 不实现网格/列表/滚动条；不懂应用业务 |

## Apps 窗结构

```
Window
└─ Column
   ├─ Row (header ~56)：常用 / 全部 Button + status Label + 加载 Button
   └─ AppsGrid : UserControl：自适应列、图标、滚动、选中、双击、右键
```

保留：deferred recreate/show、auto-hide subclass、图标 BGRA 缓存、对外 API。

## 自适应网格

按内容区宽度与最小单元格宽度计算 `cols`（不再写死 6）；少量应用时可 `cols = min(cols, count)`。

## 非目标

- 不用 `VirtualList` 画应用网格
- 本轮不把网格抽成通用 AuraLite 控件
