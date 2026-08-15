# AuraLite：列表列模型 + 表头

**Date:** 2026-08-15  
**Status:** Implemented — 2026-08-15  
**Scope:** Shared `ListColumn` for `ItemList` / `VirtualList`

## 目标

- 共享列定义与列宽分配
- 可选表头条；行视口与滚动在表头下方
- YAML / DSL 可声明；自绘可取 `ColumnRect`

## 非目标

排序、拖拽改列宽、冻结列、独立 DataGrid、改造 ListView

## API

```cpp
struct ListColumn {
  std::wstring title;
  float width = 0.f;   // >0 fixed
  float weight = 1.f;  // used when width==0
  TextAlign align = TextAlign::Left;
};

std::vector<RectF> ComputeColumnRects(float content_w,
                                      const std::vector<ListColumn>& cols,
                                      float pad_x = 8.f);

// ItemList / VirtualList:
columns(std::vector<ListColumn>);
show_header(bool);
header_height(float);
ColumnRect(float content_w, int col) const; // or via ComputeColumnRects
```

VirtualList：有 columns 时 Text 行按列绘制；`item_cell_text(index, col)` 可选，缺省仅 col0=`item_text`。

## YAML

```yaml
ItemList:
  show_header: true
  header_height: 28
  columns:
    - { title: "名称", width: 140 }
    - { title: "进度", weight: 1 }
    - { title: "操作", width: 64 }
```
