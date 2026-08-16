# Absolute 四边锚定

**Date:** 2026-08-15  
**Status:** Approved  

用法说明：[`AuraLite/LAYOUT.md`](../../../3rd-party/AuraLite/LAYOUT.md)  

## 规则（每轴独立，锚定优先）

子节点相对 `Absolute` 父内容区。水平 / 垂直分开算，互不干扰。

同一轴优先级（先匹配的生效，后面的该轴属性被忽略）：

1. **双边锚点**（`left`+`right` / `top`+`bottom`）
2. **单边锚点**
3. **`x` / `y`**（`set_pos`）
4. **`h_align` / `v_align`**（仅该轴仍自由时）
5. **原点 0**

水平细则：

1. **左+右** → `x=left`，`w=parent_w-left-right`。**忽略**该轴自有宽：`width: 100`、`fill`、`hug`、以及控件默认宽（如 Button 默认 `width: fill`）。
2. **仅左** → `x=left`，`w=自有宽`（`Fill` 则吃满到右边缘）
3. **仅右** → `w=自有宽`，`x=parent_w-right-w`（`Fill` 则从 0 拉到右边距）
4. **无水平锚** → 有 `x` 用 `x`；否则若设了 `h_align` 则按 Start/Center/End 放；否则 `x=0`。宽度用自有宽。

垂直同理（`top`/`bottom` / `y` / `height` / `v_align`）。

例：`right: 12` + `v_align: center` + 定高 → 靠右、垂直居中（垂直轴无锚点、无 `y`）。

## 与 `width` / `height` 同时写

同一轴双边锚点已经唯一决定尺寸，再写 `width` / `height` **锚点赢**。

```yaml
# 宽度 = parent_w - 8 - 8，100 被忽略
- Button: { left: 8, right: 8, width: 100 }
```

```cpp
// 同上，fixed_width(100) 被 left+right 盖掉
.left(8.f).right(8.f).fixed_width(100.f)
```

**无编译期冲突、无 YAML 加载警告**（属性是运行时组合；Button 等控件自带默认宽高，不能把「未写 width」当成错误）。正确写法：要拉伸就只写双边锚点；要固定尺寸就只写一边锚点（或 `x`/`y`）再写 `width`/`height`。

`left`+`right` 与 `height: 48` 不冲突（不同轴）。

## 非 Absolute 父节点

`Column` / `Row` / `Tile` / `Tab` **忽略**锚点与 `set_pos`（写了静默无效）。浮动子项必须放进 `Absolute`。
