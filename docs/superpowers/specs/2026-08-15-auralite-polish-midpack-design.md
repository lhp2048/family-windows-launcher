# AuraLite 中包打磨：Progress / Slider / TextArea / Combo

**Date:** 2026-08-15  
**Status:** Implemented — 2026-08-15  
**Scope:** ProgressBar 不确定态、Slider 刻度、TextArea 软换行、Combo 多选（勾选列表）

## 1. ProgressBar indeterminate

- API：`indeterminate(bool)`；为 true 时忽略 `value` 填充，画滑动高亮块。
- 动画：`Window::RegisterAnimation` / `UnregisterAnimation`（引用计数 + `SetTimer` ~33ms `Invalidate`）。
- ProgressBar 需 `BindWindow(Window*)`（与 Combo 同模式），或在 `indeterminate(true)` 时由 gallery 绑定。
- YAML：`indeterminate: true`

## 2. Slider ticks

- API：`tick_count(int n)` — `n<=1` 无刻度；`n>=2` 在轨道均分 `n` 个点（含两端）。
- 仅绘制短线（水平在轨道下，竖直在轨道旁）；不做数字标签（控制范围）。
- YAML：`tick_count: 5`

## 3. TextArea soft wrap

- API：`wrap(bool)`，默认 `true`。
- `RebuildLines(max_width)`：先按 `\n` 硬断，再按 `MeasureUiTextWidth` 贪心折行。
- 在 `Layout` 后按 `bounds.w - 2*pad` 重建视觉行；`line_starts_` 仍映射 `text_` 索引。
- 方向键按**视觉行**上下；`HOME`/`END` 为当前视觉行首尾。
- YAML：`wrap: true|false`

## 4. Combo multi-select（勾选列表）

- API：`multi(bool)`；`selected_indices(vector<int>)` / `selected_indices()`；`on_multi_changed(handler)`。
- 单选 API（`selected` / `on_changed`）在 `multi==false` 时照旧。
- ListView：`checkable(bool)` + `set_checked` / `checked_indices`；点击切换勾选且**不关闭**下拉；外部点击关闭。
- 摘要文案：0 →「未选择」；1 → 该项文本；≥2 → `已选 N 项`。
- `editable` 与 `multi` 可并存（筛选后勾选映射回原索引）。
- YAML：`multi: true`，`selected: [0, 2]` 或保持单 `selected` 用于单选。

## 非目标

虚拟 List、Tree、主题体系、Slider 刻度数字、Ctrl/Shift 多选手势。
