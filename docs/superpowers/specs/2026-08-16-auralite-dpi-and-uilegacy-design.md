# AuraLite P0：DIP 缩放 + 冻结 UILegacy

**Date:** 2026-08-16  
**Status:** Approved for planning  
**Approach:** DIP 为 UI 单位；Window 边界换算；Canvas `SetDpi(真实 DPI)`；CMake 拆 Base / UILegacy  

## 目标

1. **Per-Monitor V2 真缩放：** `auralite::ui` 在 125% / 150% / 200% 下控件、字号、命中与系统 DPI 一致；窗口拖到另一显示器时经 `WM_DPICHANGED` 立刻重算。
2. **冻结 Views 旧栈：** 默认不再编译 `AuraLite.UILegacy`；新代码禁止 `view::`。`AuraLite.Base`（MessageLoop）继续为新栈编译。

100%（96 DPI）下观感与行为与改前一致。

## 非目标

- 新栈 UIA / MSAA
- 给 `view_framework` 补 DIP
- 删除 `view_framework` / `animation/` / `gfx/` 源码
- Family Shell 视觉改版（硬编码色、自绘网格逻辑不改；它们会随 DIP 自然变大）
- 多分辨率图标 / SVG
- `WM_GETDPISCALEDSIZE` 自定义非客户区算法（V2 默认即可）
- YAML 热重载、双向绑定

## 单位契约

`auralite::ui` 内部只认 **DIP**（96 DIP = 1 逻辑英寸）。

| 层 | 单位 |
|----|------|
| YAML / fluent / `preferred_*` / `font_size` / `padding` / `spacing` / `Node::bounds` / `Measure` / `Layout` / `HitTest` | DIP |
| `Window::Create(w,h)` / `Window::CreatePopup(w,h)` | DIP |
| `GetClientRect` / `WM_MOUSE*` / `WM_MOUSEWHEEL` 屏幕点 / `WM_SIZE` / 分层 DIB / `SetWindowPos` 的 cx/cy / IMM `COMPOSITIONFORM` | 物理像素 |
| `MeasureUiTextWidth` / DirectWrite `CreateTextFormat` 字号 | DIP（已是；不改公式） |

换算只发生在 `Window`（及 `PopupHost` 放置窗口时）边界。控件实现不乘 DPI。

```cpp
namespace auralite {
constexpr float kDipDpi = 96.f;
float PxFromDip(float dip, float dpi);  // dip * dpi / 96
float DipFromPx(float px, float dpi);  // px * 96 / dpi
}
```

- `dpi <= 0` 时按 `kDipDpi` 处理。
- 窗口外框像素用 **ceil**，避免内容被裁 1px。
- 鼠标 / 布局用 float，不取整到整数 DIP。

删除「RT 永远 96 DPI」的像素契约注释，改为上述表。`canvas.h` 的 `kUiDpi` 改名为 `kDipDpi`，含义改为「DIP 基准」，不再当作 render target DPI。

## 架构

```
YAML / DSL / 业务  ──DIP──►  Node 树（Measure / Layout / HitTest / Paint）
                                ▲
                                │ DIP 客户区 / DIP 鼠标
                                │
Win32 像素 ◄──PxFromDip/DipFromPx──► Window
                                │
                                ▼
                         Canvas SetDpi(windowDpi)
                         HWND RT 像素尺寸 = 客户区物理像素
                         绘制命令仍是 DIP
```

当年 hover 错位的根因：布局/命中用客户区像素，D2D 默认按系统 DIP 画。本设计两边都改成 DIP，RT DPI 设成窗口真实值，三者重新对齐。

## 组件

### `auralite::Canvas`

- 成员 `float dpi_ = kDipDpi`。
- `Init` / `InitLayered` / 设备重建：从 `GetDpiForWindow(hwnd)` 取 DPI（失败则 96），`CreateHwndRenderTarget` / DC RT 的 dpi 参数与 `SetDpi` 都用该值，**不再写死 96**。
- HWND RT 的 `D2D1_SIZE_U`、分层 DIB 宽高仍是 **物理像素**。
- 新增 `void SetDpi(float dpi)`：更新 `dpi_` 并在已有 RT 上 `SetDpi`；供 `WM_DPICHANGED` 使用。
- `DrawText` / `FillRect` 等继续接收 DIP 矩形；D2D 按 RT DPI 映射。
- `MeasureUiTextWidth` 保持独立 DWrite 工厂、96 DIP 字号；与 DIP 布局一致。

### `auralite::ui::Window`

- 成员 `float dpi_ = kDipDpi`；`float dpi() const`。
- 创建前：`MonitorFromPoint`（光标，失败则主屏）+ `GetDpiForMonitor`（MDT_EFFECTIVE_DPI）；失败则 96。
- `Create(title, w, h)`：`w,h` 为 DIP。外框像素 = ceil(DIP × dpi/96) 后交给 `CreateWindowEx`。创建成功后 `GetDpiForWindow` 写回 `dpi_`，并 `canvas_.SetDpi`。
- `CreatePopup(owner, w, h)`：同样把 DIP 转像素；分层窗口的 DIB 按客户区像素建。
- `ClientRectF()`：`GetClientRect` 像素 → `DipFromPx`，返回 DIP 矩形。`OnPaint` 用它 `Layout`。
- `DispatchMouse`：客户区/滚轮点像素 → DIP 再 HitTest。
- `OnSize(width,height)`：像素缓冲区 `canvas_.Resize`；`layout_dirty_`。宽度高度来自 `WM_SIZE`，仍是像素。
- `UpdateImeCandidatePos`：`focused_->bounds()`（DIP）→ 像素再设 `COMPOSITIONFORM`。
- `WM_DPICHANGED`（见下）。

DPI API 在 AuraLite.UI 目标内可用（`_WIN32_WINNT=0x0A00`）。`GetDpiForWindow` / `GetDpiForMonitor` 直接调用；返回 0 则回落 96。

### `WM_DPICHANGED`

`wParam` 低/高字为新 DPI（x/y 相同）。`lParam` 为建议 `RECT`（屏幕像素）。

1. `dpi_ = 新 DPI`；`canvas_.SetDpi(dpi_)`。
2. **非 popup：** `SetWindowPos` 到建议矩形（`SWP_NOZORDER | SWP_NOACTIVATE`）。
3. **popup：** 不用建议矩形（菜单尺寸由内容决定）。对 `root_` `Measure`（DIP）后 `SetWindowPos` 宽高 = ceil(PxFromDip)。
4. 按新客户区像素 `canvas_.Resize`；`RequestLayout`；`Invalidate`。
5. 返回 0，不交给 `DefWindowProc` 再改一次位置。

拖到另一屏时系统会发这条消息；不另做轮询。

### `PopupHost`

- `MeasureFit` 仍返回 DIP。
- `CreatePopup` 传入 DIP。
- `PlaceRoot` / `PlaceChild`：`SetWindowPos` 的 cx/cy 用 `PxFromDip`；`POINT` / 工作区 / 显示器矩形保持屏幕像素。
- `kBottomLeftAtPoint` 的 `desired.y -= content.h` 改为减去 **像素** 高度（`PxFromDip(content.h, dpi)`）。
- `Submenu::AnchorScreenRect`：先把 `bounds_`（DIP）转成客户区像素，再 `ClientToScreen`；返回的 `w/h` 也是像素。`Push` 的 `anchor_screen` 契约保持「屏幕像素」。

### Family Shell

- 不改业务布局数字（已按「逻辑像素」书写，将变成 DIP）。
- `wWinMain` 已 `Per-Monitor V2`，无需再调一次。
- 不链 UILegacy，仅在 `FamilyShell.App.vcxproj` 注释写明禁止加回。

## 冻结 UILegacy

### CMake

| 选项 | 默认 | 含义 |
|------|------|------|
| `AURALITE_BUILD_BASE` | **ON** | `AuraLite.Base`（含 MessageLoop） |
| `AURALITE_BUILD_UILEGACY` | **OFF** | `AuraLite.UILegacy` + `test_view` / `test_dwrite` / `test_wic_bitmap` |
| `AURALITE_BUILD_LEGACY` | 未设 | **兼容别名** |

别名规则（显式 `-D` 时）：

- `AURALITE_BUILD_LEGACY=ON` → `BASE=ON` 且 `UILEGACY=ON`（旧「两库都编」）。
- `AURALITE_BUILD_LEGACY=OFF` → `UILEGACY=OFF`；**BASE 仍为 ON**（与今日 `OFF` 会拆掉 MessageLoop、让 `auralite_ui` FATAL 不同）。文档必须改掉「关 LEGACY = 关一切旧库」的表述。

`auralite_ui` 只要求 `AURALITE_BUILD_BASE`；不再要求 UILegacy。

`library.sln` / `AuraLite.UILegacy.vcxproj` 保留，供显式打开旧工程；CMake 默认不编它。

### 文档与禁令

- `README.md`：新代码只链 `AuraLite::UI` + `AuraLite::Base`；禁止 `view::` / `AuraLite.UILegacy`。
- `CODING.md`：评审清单增加「未引入 `view::` 到新功能」。
- 不删 `view_framework` 源码。

## 测试

### 自动化（控制台 `dpi_test`）

对 DPI ∈ {96, 120, 144, 192}：

- `PxFromDip(96, dpi) == dpi`（96 DIP 宽 = 1 逻辑英寸 = dpi 物理像素）。
- `DipFromPx(dpi, dpi) == 96`。
- 往返：`DipFromPx(PxFromDip(x, dpi), dpi)` 与 `x` 误差 < 0.01（float）。
- `dpi <= 0` 时与 96 相同。
- 窗口像素：`ceil(PxFromDip(800, 144)) == 1200`。

不强制 GUI 自动化（无现成测 HWND 的框架）。

### 回归

- `ui_layout_test` 不改，必须仍过（纯 Node，无 HWND）。
- `theme_test` / `reactive_test` 仍过。

### 手测

- `ui_gallery`：系统 100% 与改前对比无明显差异。
- 系统 150%：按钮/字明显变大；hover 热区与绘制重合。
- 把 `ui_gallery` 从 100% 屏拖到 150% 屏：客户区重排，无错位 hover。
- 右键 `PopupHost` 菜单在两档 DPI 下尺寸与命中正确。

## 错误处理

- DPI API 失败 → 96，行为等于今日。
- `SetWindowPos` 失败 → 仍更新 `dpi_` 与 RT，避免绘制/命中继续用旧 DPI。
- 设备丢失路径：重建 RT 时再次 `SetDpi(dpi_)`，不得写回 96。

## 风险

- Family Shell 里按「物理像素」微调过的自绘（任务条高度、图标格）会随系统缩放变大——这是 P0 要的结果，不是回归。
- 分层 popup 的 DIB 必须跟客户区像素一致，否则 alpha 错位；Resize 与 SetDpi 要成对。
- `CreateWindow` 的 w/h 是外框，客户区略小；今日已如此。DIP 外框按同一方式放大，不在本 spec 改非客户区。
