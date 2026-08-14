# AuraLite Menu Design

**Date:** 2026-08-13  
**Status:** Approved (user)

## Goal

Lightweight popup menu for AuraLite Views, first used by Textfield edit context menu.

## Approach

- `MenuModel`: command / separator items, enable state
- `MenuRunner`: Win32 `CreatePopupMenu` + `TrackPopupMenu` (system look, Win7+)
- Wire via existing `View::ContextMenuController`
- Textfield implements controller and shows 剪切/复制/粘贴/全选

## Non-goals (this round)

- Self-drawn menu skins
- Nested submenus
- Menu bar
