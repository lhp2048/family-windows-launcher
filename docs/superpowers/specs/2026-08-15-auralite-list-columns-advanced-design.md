# AuraLite：列表列排序 / 拖宽 / 冻结

**Date:** 2026-08-15  
**Status:** Implemented — 2026-08-15  
**Depends on:** list-columns header

## 顺序

1. **点击排序**：`sortable` 列点击表头循环 无 → 升 → 降；画 ▲/▼；`on_sort_changed(col, dir)`（数据重排由业务/回调侧完成）
2. **拖拽改列宽**：分隔线拖拽；weight 列首次拖动时固化为固定宽；`min_col_width`
3. **冻结列**：`frozen_count`；内容宽超视口时横向 `scroll_x`；表头与 VirtualList 多列单元格冻结区固定

## 非目标

独立 DataGrid、多列同时排序、触摸手势
