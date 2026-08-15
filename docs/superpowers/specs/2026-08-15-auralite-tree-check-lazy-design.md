# AuraLite：TreeView 勾选 + 懒加载

**Date:** 2026-08-15  
**Status:** Implemented — 2026-08-15  
**Depends on:** TreeView 简版

## 勾选

- `checkable(bool)`；`TreeCheckState { Unchecked, Checked, Partial }`
- 点勾选框；父汇总、子随父（默认 cascade）
- `on_check_changed(id, state)`；Space 切换勾选
- YAML：`checkable`、节点 `checked`

## 懒加载

- 节点 `lazy`：无子也可显示展开三角
- 首次展开 → `on_load_children(id)`；业务 `AddChild` 后 `NotifyChildrenLoaded(id)`
- YAML：`lazy: true`

## 非目标

多选、拖拽、图标、加载动画
