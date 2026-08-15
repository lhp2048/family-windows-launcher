# AuraLite 布局：weight + 交叉轴对齐

**Date:** 2026-08-15  
**Status:** Approved（方案 A）  
**Scope:** `Column` / `Row` only  

## 目标

对齐 DuiLib 常用能力：主轴剩余空间按 **weight** 分配；交叉轴 **Start / Center / End**。不做主轴打包对齐、不做 `space_between`。

## API

- `enum class Align { Start, Center, End }`
- `Node::weight(float)` 默认 `0`
- `Node::cross_align(Align)`；未设置时用容器 `child_align`（默认 `Start`）
  - 不用 `align` 作布局名：`Label::align(TextAlign)` 已表示文本对齐
- `Column` / `Row`：`child_align(Align)`

## 主轴 flex 规则

仅当子项主轴为 **`SizePolicy::Fill`** 时参与分剩余空间；`weight` 为比例（`<=0` 视为 1）。  
**Fixed / Hug 上的 `weight` 被忽略**（避免盖掉固定尺寸）。

流程：先量非 Fill 固有主轴尺寸 → 剩余按权重分给 Fill 子项 → 若无 Fill 子项，多余空间由容器 **`main_align`**（Start/Center/End）打包。

## 交叉轴

- `Column`：水平对齐；宽 `Fill` 仍拉满。
- `Row`：垂直对齐；高 `Fill` 仍拉满。

## YAML

`weight`、`cross_align: start|center|end`（非 Label 也可用 `align` 作为 `cross_align` 别名）、容器 `child_align`。  
Label 的 `align` 仍为文本对齐。

## 非目标

`Tile` / `Tab` / `Absolute` 不改；主轴 `main_align` / `space_between` 不做。
