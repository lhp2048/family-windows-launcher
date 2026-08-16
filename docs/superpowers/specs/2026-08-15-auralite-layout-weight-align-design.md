# AuraLite 布局：weight + 屏幕轴对齐

**Date:** 2026-08-15  
**Updated:** 2026-08-16（`h_align` / `v_align` 取代 main/cross 命名）  
**Status:** Approved  
**Scope:** `Column` / `Row`（对齐语义）；Absolute 自由轴见锚定 spec  

用法说明：[`AuraLite/LAYOUT.md`](../../../3rd-party/AuraLite/LAYOUT.md)

## 目标

对齐 DuiLib 常用能力：主轴剩余空间按 **weight** 分配；空白里的放置按**屏幕轴** `h_align` / `v_align`（Start / Center / End）。不做 `space_between`。

## API

- `enum class Align { Start, Center, End }`（水平 start=左；垂直 start=上）
- `Node::weight(float)` 默认 `0`
- `Node::h_align` / `v_align`；未设置时用父容器在该轴上的默认
  - 不用 `align` 作布局名：`Label::align(TextAlign)` 已表示文本对齐
- `Column::h_align`：孩子们左右默认；`Column::v_align`：无 fill 子项时整包上下打包
- `Row::h_align`：无 fill 子项时整包左右打包；`Row::v_align`：孩子们上下默认

Column 忽略孩子的 `v_align`；Row 忽略孩子的 `h_align`。

## 主轴 flex 规则

仅当子项主轴为 **`SizePolicy::Fill`** 时参与分剩余空间；`weight` 为比例（`<=0` 视为 1）。  
**Fixed / Hug 上的 `weight` 被忽略**（避免盖掉固定尺寸）。

流程：先量非 Fill 固有主轴尺寸 → 剩余按权重分给 Fill 子项 → 若无 Fill 子项，多余空间由容器在主轴上的 `h_align`（Row）或 `v_align`（Column）打包。

## 交叉轴（屏幕轴）

- `Column`：看 `h_align`；宽 `Fill` 仍拉满。
- `Row`：看 `v_align`；高 `Fill` 仍拉满。

## YAML

`weight`、`h_align` / `v_align`: `start|center|end`。Label 的 `align` 仍为文本对齐。

## 非目标

百分比尺寸、`elevation`、`space_between`。
