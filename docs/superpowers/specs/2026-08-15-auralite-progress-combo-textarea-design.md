# AuraLite 控件：ProgressBar / Slider / Combo / TextArea

**Date:** 2026-08-15  
**Status:** Approved  

## 范围

| 控件 | 行为 |
|------|------|
| ProgressBar | `value`∈[0,1]，只读轨道+填充 |
| Slider | 水平/竖直；`value`∈[0,1]，`step` 键盘步进，`on_changed`；点轨道跳转 |
| Combo | 单选下拉；Window popup；`editable` 筛选；展开后方向键/Enter；滚出可视区自动收起 |
| TextArea | 多行纯文本 + 纵向滚动 + IME/选区/快捷键 |

**非目标：** 富文本、刻度数字标签、Ctrl/Shift 多选手势、虚拟列表、Tree、主题体系。

## Window

`SetPopup` / `ClearPopup`；Paint/HitTest 优先 popup；点击外部 ClearPopup。
