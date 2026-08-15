# AuraLite 控件：ProgressBar / Slider / Combo / TextArea

**Date:** 2026-08-15  
**Status:** Approved  

## 范围

| 控件 | 行为 |
|------|------|
| ProgressBar | `value`∈[0,1]，只读轨道+填充 |
| Slider | 水平可拖，`value`∈[0,1]，`on_changed`；点轨道跳转 |
| Combo | 单选下拉；Window popup 层挂 ListView |
| TextArea | 多行纯文本 + 纵向滚动 + IME/选区/快捷键 |

**非目标：** 富文本、竖直 Slider、可编辑 Combo。

## Window

`SetPopup` / `ClearPopup`；Paint/HitTest 优先 popup；点击外部 ClearPopup。
