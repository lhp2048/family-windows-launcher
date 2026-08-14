# AuraLite 修订开发计划（D2D 唯一渲染后端）

> **For agentic workers:** REQUIRED SUB-SKILL: Use `superpowers:subagent-driven-development` (recommended) or `superpowers:executing-plans` to implement task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.
>
> **Supersedes:** `docs/superpowers/plans/2026-08-14-auralite-phase1-d2d.md`（旧阶段一仅 Canvas+Demo，**作废**）  
> **Related:** 原《AuraLite 项目开发计划书》阶段划分同步按本文调整

**Goal:** 在 `master` 上将 AuraLite Views 控件树的**全部自绘渲染**切换为 Direct2D + DirectWrite；**禁止**业务绘制路径继续使用 GDI+；`test_view` 与 `d2d_demo` 文字/图形观感应同属 D2D 清晰度一档。

**Architecture:** 保留现有 `view::View` / Widget / Layout / 控件 API，把 `gfx::Canvas` 的实现从 `CanvasGdiplus` 换成 D2D 后端（或让 `gfx::Canvas` 内部委托 `auralite::Canvas`）。`WidgetWin` 离屏缓冲与回屏改为 HWND D2D RenderTarget（或 DXGI swap chain）。控件 `Paint()` 继续调 `gfx::Canvas` 抽象，无需逐个控件重写业务逻辑；逐控件验收绘制结果。`1.x` 分支继续冻结 GDI+ 方案供 Family Shell；`master` 不再保留可切换的 GDI+ 后端。

**Tech Stack:** C++20（新模块）/ 过渡期控件可 C++14→20；CMake + VS2022；Direct2D 1.1+、DirectWrite、WIC；Win32。

## Global Constraints

- 分支：`master` 为唯一 D2D 开发线；`1.x` 不合并本计划破坏性改动，直至明确迁移窗口
- **硬约束：AuraLite 自绘路径零 GDI+**——不得再链接/调用 `gdiplus` 完成 Clear / Rect / String / Bitmap blit；代码树中 `canvas_gdiplus.*` 在阶段一结束前删除或移出构建
- 允许例外（非 AuraLite 画布）：系统 HWND 自绘（`NativeButton` / `NativeControlWin`）、系统弹出菜单（`TrackPopupMenu`）。阶段一须在 README 标明「原生宿主不走 D2D」；默认 demo **不依赖**原生按钮完成主路径验收
- 产物目录统一：`bin|lib/<Platform>/<Config>/`
- 验收以 `test_view`（DPI PerMonitorV2）目视 + 冒烟为主；文字清晰度对齐 `d2d_demo` / 系统标题栏档
- 平台：Windows 10+ 为 D2D 主目标（可保留 Win7 API 下限，但不为 XP/GDI+ 回退）

---

## 0. 计划变更说明

| 项 | 旧计划 | **新计划（本文）** |
|----|--------|-------------------|
| 阶段一 | CMake + D2D Canvas + 最小 Demo；Views 仍 GDI+ | **现有全部自绘控件渲染替换为 D2D；移除 GDI+** |
| 双轨渲染 | `auralite::Canvas` 与 `gfx::CanvasGdiplus` 长期并存 | 阶段一结束仅保留 D2D；Demo 与 test_view 同一后端 |
| 阶段二 | 声明式（YAML / 链式）+ ViewFactory | **不变目标**，前置条件改为「已在 D2D Views 上」 |
| 阶段三 | 协程 + 响应式 | 不变 |
| 阶段四 | 热重载 + 调试面板 + 文档 | 不变 |

**已完成可计入新阶段一的前置（勿重做）：**

- [x] 根 `CMakeLists.txt`、`auralite::Canvas` / `Image`、设备丢失、`d2d_demo`
- [x] CMake 编 `AuraLite.Base` / `AuraLite.UI` / `test_*`，输出目录与 sln 统一
- [x] 基础控件功能（Label / Textfield / … / ListView）在 **GDI+** 下可用（需迁渲染，不重写交互）

---

## 1. 阶段总览

| 阶段 | 名称 | 关键交付 | 完成定义 |
|------|------|----------|----------|
| **一** | D2D 唯一渲染 + 控件验收 | `gfx::Canvas`→D2D；`WidgetWin` 回屏 D2D；全自绘控件在 `test_view` 清晰；移除 GDI+ | 无 `gdiplus.lib` 依赖；`test_view` 文字观感≈`d2d_demo` |
| **二** | 声明式 UI 核心 | yaml-cpp、ViewFactory、Row/Column、YAML+链式 Demo | 登录窗双轨一致 |
| **三** | 异步与响应式 | C++20 协程 Awaiter、轻量绑定 | 少手写 `Invalidate` |
| **四** | 工具链 | YAML 热重载、调试面板、文档与示例库 | 改 YAML 秒刷新 |

下文 **Task 1–N 仅展开阶段一**（当前优先级）。阶段二～四在阶段一验收通过后另开实施计划。

---

## 2. 阶段一文件地图

| 路径 | 职责 |
|------|------|
| `auralite/canvas.h`, `auralite/canvas_d2d.cpp` | 已有 D2D 原语；扩展以覆盖 `gfx::Canvas` 所需能力 |
| `gfx/canvas.h` | 保持控件面向的抽象 API |
| `gfx/canvas_d2d.h`, `gfx/canvas_d2d.cpp` | **新建**：`gfx::Canvas` 的 D2D 实现（可包装 `auralite::Canvas` 或共享 factory） |
| `gfx/canvas.cc`（或现有 factory） | `CreateCanvas()` 只返回 D2D 实现 |
| `gfx/canvas_gdiplus.*` | **删除出构建** → 物理删除 |
| `gfx/platform_font_win.*` | 字体度量改 DirectWrite，去掉对 GDI+ MeasureString 依赖 |
| `gfx/platform_bitmap_win.*` / 位图加载 | 解码改 WIC；像素交给 D2D bitmap |
| `view_framework/widget/widget_win.*` | 离屏 `contents_` 改为 D2D canvas；`PaintNow` / `WM_PAINT` 回屏 |
| `view_framework/widget/root_view.cpp` | 去掉 `AsCanvasGdiplus()` / Gdiplus::Color |
| `view_framework/controls/**` | 原则上只改依赖 GDI+ 类型的代码；多数 `Paint` 可不动 |
| `CMakeLists.txt`, `AuraLite.UI.vcxproj` | 去 `gdiplus`，链 `d2d1` `dwrite` `windowscodecs` |
| `test_view/main.cpp`, `examples/d2d_demo/main.cpp` | 对照验收；README 更新 |
| `README.md` | 阶段一完成定义与「零 GDI+」声明 |

**控件验收清单（阶段一必须全部过）：**

Label、Textfield（含密码/选区）、Checkbox、RadioButton、Switch、ImageView、ScrollView、ListView、TextButton / ImageButton / CustomButton、SingleSplitView、背景/边框/主题绘制路径、（可选）Native* 仅作「系统自绘例外」说明。

---

### Task 1: `gfx::Canvas` D2D 实现骨架

**Files:**
- Create: `family_win_desktop/3rd-party/AuraLite/gfx/canvas_d2d.h`
- Create: `family_win_desktop/3rd-party/AuraLite/gfx/canvas_d2d.cpp`
- Modify: `family_win_desktop/3rd-party/AuraLite/gfx/canvas.h`（去掉对 `CanvasGdiplus` 的对外依赖；`AsCanvasGdiplus` → `AsCanvasD2D` 或删除 downcast）
- Modify: 现有 `CreateCanvas` 实现文件（搜索 `CreateCanvas` 定义处）

**Interfaces:**
- Consumes: `auralite::Canvas` 的 factory/render target 能力，或直接持有 `ID2D1RenderTarget` / `ID2D1BitmapRenderTarget`
- Produces: `gfx::Canvas* CreateCanvas(int w, int h, bool opaque)` 返回 D2D 实现；实现至少：`Clear`、`FillRect`、`DrawRect`、`DrawStringInt`、`Save`/`Restore`、裁剪、`DrawBitmap*`（控件常用子集）

- [x] **Step 1:** 列出 `gfx::Canvas` 全部纯虚函数，在 `CanvasD2D` 中声明并先 `NOTREACHED`/空实现，确保能编译进 `AuraLite.UI`
- [x] **Step 2:** 实现离屏 `ID2D1BitmapRenderTarget`（或 WIC bitmap + D2D DC）与 `BeginDraw`/`EndDraw`
- [x] **Step 3:** 实现 `Clear` / `FillRectInt` / `DrawRect`（颜色用 `gfx::Color` → `D2D1_COLOR_F`）
- [x] **Step 4:** `CreateCanvas` 工厂只 new `CanvasD2D`；临时保留 GDI+ 文件但不再被 factory 使用
- [x] **Step 5:** CMake/`AuraLite.UI` 加入新文件并编译通过

```bash
cmake --build build --config Debug --target AuraLite.UI
```

Expected: 成功生成 `lib/x64/Debug/AuraLite.UI.lib`

- [x] **Step 6:** Commit `feat(gfx): add CanvasD2D skeleton and factory switch`

---

### Task 2: DirectWrite 文本路径（对齐 d2d_demo）

**Files:**
- Modify: `gfx/canvas_d2d.cpp`
- Modify: `gfx/platform_font_win.cpp` / `.h`
- Modify: `auralite/canvas_d2d.cpp`（若抽取共享 `TextLayout` 辅助，可放到 `gfx/dwrite_text.h`）

**Interfaces:**
- Consumes: `IDWriteFactory`、`gfx::Font` 的家族名/字号
- Produces: `DrawStringInt` 支持现有 flags 子集：`TEXT_ALIGN_*`、`TEXT_VALIGN_*`、`NO_ELLIPSIS`、`MULTI_LINE`（至少 Label/Button/Textfield 用到的组合）

- [x] **Step 1:** 用 DirectWrite 测宽替换 `PlatformFontWin` 里对 `CanvasGdiplus::SizeStringInt` 的调用
- [x] **Step 2:** `DrawStringInt` 走 `DrawText` / `DrawTextLayout`，默认启用 ClearType 兼容的 text antialias mode（与 HWND/RT 格式匹配）
- [x] **Step 3:** 在 `d2d_demo` 旁或临时小窗对比同一字符串；或在 `test_view` 顶部 Label 目视
- [x] **Step 4:** Commit `feat(gfx): DirectWrite text metrics and DrawStringInt`

---

### Task 3: WidgetWin / RootView 接入 D2D 回屏

**Files:**
- Modify: `view_framework/widget/widget_win.h`（`contents_` 类型）
- Modify: `view_framework/widget/widget_win.cpp`（`PaintNow`、缓冲创建）
- Modify: `view_framework/widget/root_view.cpp`（去掉 Gdiplus Clear）

**Interfaces:**
- Consumes: `gfx::CanvasD2D` 离屏或 HWND RT
- Produces: `WM_PAINT` / `PaintNow` 后客户区显示 Views 树；resize 重建 RT

- [x] **Step 1:** `WidgetWin` 不再持有 `CanvasGdiplus`；改为 `Canvas` 基类指针或 `CanvasD2D`
- [x] **Step 2:** 绘制流程：`BeginDraw` → `root_view_->ProcessPaint(canvas)` → `EndDraw` → present（HWND RT 或 BitBlt 自 D2D bitmap——优先 HWND RT 避免二次拷贝）
- [x] **Step 3:** 处理设备丢失（`D2DERR_RECREATE_TARGET`）与 DPI 变更（已有 manifest 时按物理像素设 RT）
- [x] **Step 4:** 编译并运行 `test_view`；窗口应能显示（允许个别控件字形未对齐）
- [x] **Step 5:** Commit `feat(widget): paint Views tree via Direct2D`

---

### Task 4: 位图 / ImageView / 按钮图标 WIC 化

**Files:**
- Modify: `gfx/platform_bitmap_win.*`（或等价 Bitmap 加载）
- Modify: `view_framework/app/resource_bundle.cpp`（若仍 GDI+ 解码）
- Modify: `gfx/canvas_d2d.cpp`（`DrawBitmapInt`）

- [x] **Step 1:** 资源位图加载改为 WIC → BGRA → `ID2D1Bitmap` 或 `gfx::Bitmap` 像素缓冲
- [x] **Step 2:** `ImageView` / `ImageButton` / favicon 在 `test_view` 可见
- [x] **Step 3:** Commit `feat(gfx): WIC bitmap path for D2D DrawBitmap`

---

### Task 5: 逐控件绘制验收（自绘清单）

**Files:**
- Modify only if paint 直接依赖 GDI+ 类型：`view_framework/controls/**`
- Modify: `test_view/main.cpp`（必要时加对比说明 Label）
- Modify: `README.md` 验收表

**Controls（每项勾选 = test_view 中目视通过 + 无 GDI+ 断言）：**

- [x] Label / 标题色
- [x] Textfield 文本、选区、插入符、密码圆点
- [x] Checkbox / RadioButton / Switch
- [x] ListView 选中高亮 + ScrollView 滚动条与裁剪
- [x] TextButton / ImageButton（含不同对齐）
- [x] SingleSplitView 分隔与背景
- [x] 面板 `Background` / `Border`

- [x] **Step 补洞:** 任一控件若调用 `AsCanvasGdiplus` 或 Gdiplus 类型，改为抽象 API 或 D2D 路径
- [x] **Step 提交:** `test(test_view): accept all controls on D2D backend`

---

### Task 6: 移除 GDI+（硬验收）

**Files:**
- Delete or stop compiling: `gfx/canvas_gdiplus.cpp`, `gfx/canvas_gdiplus.h`
- Modify: `CMakeLists.txt` / `LegacySources.cmake` / `AuraLite.UI.vcxproj`
- Modify: 全库去掉 `#include <gdiplus.h>`、`gdiplus.lib`、`GdiplusInitializer`（若仅服务 GDI+）
- Modify: `gfx/gdiplus_initializer.*` — 删除或改为空操作并移出链接

- [x] **Step 1:** `rg -i gdiplus` 在 `3rd-party/AuraLite` 下应为 **零**业务命中（第三方注释除外）；构建脚本无 `gdiplus`
- [x] **Step 2:**

```powershell
cmake --build build --config Debug
.\bin\x64\Debug\test_view.exe
.\bin\x64\Debug\d2d_demo.exe
.\bin\x64\Debug\test_base.exe
```

Expected: 三可执行文件均成功；`test_view` 文字清晰度接近 `d2d_demo`

- [x] **Step 3:** README 写明「master 渲染后端：仅 Direct2D；GDI+ 已移除」
- [x] **Step 4:** Commit `chore: remove GDI+ backend from AuraLite master`

---

### Task 7: 阶段一收口文档与里程碑

**Files:**
- Modify: `family_win_desktop/3rd-party/AuraLite/README.md`
- Modify: 本文勾选状态；可选更新 `scripts/_plan_extract.txt` 旁注「以修订计划为准」

- [x] **Step 1:** README「阶段一」改为本文完成定义，并链到本文件
- [x] **Step 2:** 记录已知例外：`Native*` / 系统菜单
- [x] **Step 3:** 标注阶段二入口：`ViewFactory` + yaml-cpp（渲染已 D2D，无需再迁画布）

---

## 3. 阶段二～四（调整后摘要，实施时另开 plan）

### 阶段二 — 声明式 UI 核心
- 集成 yaml-cpp；`ViewFactory`；属性注入；C++ 链式 API
- `Column` / `Row` + padding/spacing
- Demo：`login_window.yaml` 与链式版一致  
- **依赖：** 阶段一 D2D Views 已稳定

### 阶段三 — 异步与响应式
- message_framework 协程 Awaiter；UI 线程安全投递
- 轻量依赖追踪 / 自动刷新

### 阶段四 — 工具链
- YAML 热重载；控件树/布局框/帧率调试面板；API 与 Mini YAML 文档

---

## 4. 风险与应对

| 风险 | 影响 | 应对 |
|------|------|------|
| `gfx::Canvas` API 面过大，一次迁不完 | 进度拖延 | Task 1 先覆盖控件实际调用的子集；`rg Draw` 统计后按使用频率实现 |
| ClearType + 透明层 | 文字发糊 | 不透明主 RT；与旧 GDI+ 踩坑同样避免错误 alpha 合成 |
| Textfield 选区/插入符依赖像素测量 | 光标错位 | Task 2 先锁定 DirectWrite 测宽与 `DrawStringInt` 同一 layout |
| Native 控件仍是 GDI 系统绘制 | 观感不一致 | 阶段一 demo 避免主路径依赖；文档标明例外 |
| Family Shell 仍链 `1.x` | 短期两套后端 | 不强制 Shell 跟 master，直至阶段一验收 + 迁移窗口 |

---

## 5. 里程碑检查表（阶段一）

- [x] `CreateCanvas` 仅 D2D
- [x] `WidgetWin` 回屏 D2D
- [x] 验收清单全部控件通过
- [x] 仓库无 GDI+ 链接与绘制调用
- [x] `test_view` 与 `d2d_demo` 文字观感同一档
- [x] README / 本计划勾选更新

---

## Self-Review

1. **Spec coverage:** 「全部控件替换」「不能保留 GDI」「全用 D2D」→ Task 1–6；声明式及以后 → §3。  
2. **Placeholder scan:** 无 TBD；Native 例外已写明。  
3. **Type consistency:** 统一经 `gfx::Canvas`；工厂与 `WidgetWin::contents_` 均指向 D2D 实现。
