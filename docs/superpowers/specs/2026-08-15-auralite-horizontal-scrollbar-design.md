# AuraLite：横向滚动条

**Date:** 2026-08-15  
**Status:** Implementing  

## 目标

抽取 `HorizontalScrollbar`，与 `VerticalScrollbar` 对称；供带列宽溢出的 `ItemList` / `VirtualList` 显示底边轨道并拖拽。

## 双条并存

- 竖条占右：`ViewportWidth` 减 `VerticalScrollbar::kWidth`
- 横条占底：`ViewportHeight` 减 `HorizontalScrollbar::kHeight`
- 右下角留空（两轨不相交）
- 两遍判定：先估竖条 → 估横条 → 再校正竖条

## 非目标

`ScrollView` / `TreeView` 仍仅纵向；主题色定制延后。
