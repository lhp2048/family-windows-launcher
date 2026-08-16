# AuraLite 可点控件 Hover / Pressed 配色

**日期:** 2026-08-15  
**状态:** 已定稿（用户确认「都加」= 方案 C）

## 目标

按钮类与勾选类控件统一具备 hover / pressed 视觉反馈，并支持可选颜色覆盖。

## API

| 控件 | 默认 hover | 默认 pressed | 可覆盖 |
|------|------------|--------------|--------|
| `Button` | Theme `accent_hover`；若只设了 `bg` 则相对 `bg` 提亮 | Theme `accent_pressed`；若只设了 `bg` 则相对 `bg` 压暗 | `bg` / `bg_hover` / `bg_pressed` |
| `ImageButton` | Theme `accent_soft` | Theme `border` | 同上；默认底 `surface_alt` |
| `Checkbox` / `Radio` / `Switch` | Theme `accent_soft` 铺在 bounds | 略压暗的 hover 色 | `bg_hover` / `bg_pressed` |

DSL 与 YAML（`#RRGGBB` / `#RRGGBBAA`）同步暴露上述属性。

## 非目标

- 不改 Theme token 集合
- 不新增动画
- UserControl 自绘 hover 仍由业务负责
