# AuraLite：TreeView 设计（简版）

**Date:** 2026-08-15  
**Status:** Implemented  

## 范围

- 新控件 `TreeView`：内置节点表（`AddRoot` / `AddChild`）
- 展开/折叠、深度缩进、单选、自带纵向滚动（只画可见行）
- 键盘：↑↓ Home/End；← 收起或跳父；→ 展开或进首子；Enter/Space 切换展开
- YAML：`nodes:` 嵌套 `text` / `expanded` / `children`

## 非目标

- 多选、拖拽、每行自定义 Node 池
- （已实现）勾选三态、懒加载远程子节点 — 见 `2026-08-15-auralite-tree-check-lazy-design.md`
