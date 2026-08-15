# Absolute 四边锚定

**Date:** 2026-08-15  
**Status:** Approved  

## 规则（锚定优先）

子节点相对 `Absolute` 父内容区：

1. **左+右** → `x=left`，`w=parent_w-left-right`（忽略自有宽）  
2. **仅左** → `x=left`，`w=自有宽`（`Fill` 则吃满到右边缘）  
3. **仅右** → `w=自有宽`，`x=parent_w-right-w`（`Fill` 则从 0 拉到右边距）  
4. **无水平锚** → `x`（`set_pos`）+ 自有宽  

垂直同理（`top`/`bottom` / `y`）。

`Column`/`Row`/`Tile`/`Tab` 忽略锚点与 `set_pos`。
