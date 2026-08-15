# AuraLite：全局主题 / 样式（YAML）

**Date:** 2026-08-15  
**Status:** Approved for planning  
**Approach:** 全局 Theme（语义 token）+ YAML 主题表；控件可稀疏覆盖

## 目标

- 去掉 `auralite::ui` 中散落的硬编码色值与默认字体。
- 支持通过 YAML 注册/切换主题（至少内置 Light + 成对 Dark）。
- **全局 Theme 是默认配置**；单个控件仍可覆盖部分外观字段。

## 非目标

- 多窗口各自不同主题
- 控件级 CSS class / 完整 style 表（`button.bg` 键爆炸）
- 跟随系统深色自动切换（二期可探测后调 `SetActive`）
- 运行时热重载 YAML（第一版启动/显式加载即可）
- 换肤过渡动画

## 架构

```
themes/*.yaml  ──Register──► ThemeManager（按 name）
                               │
                          SetActive(name)
                               │
                               ▼
                      Active ThemeTokens
                               │
              ┌────────────────┼────────────────┐
              ▼                ▼                ▼
           Window           Button           ItemList …
         (window_bg)    (token 或覆盖)     (token 或覆盖)
```

- **`ThemeTokens`**：语义色 + 字体（见下表）。
- **`Theme`**：`name` + `ThemeTokens`。
- **`Theme` 门面 / `ThemeManager`**：注册表 + 当前激活主题；`SetActive` 后通知已注册 Window `Invalidate`。

Paint 路径：

```cpp
const ThemeTokens& t = Theme::Active();
// 有控件覆盖则用覆盖，否则用 t.xxx
```

## Token 清单

### 颜色

| Token | 用途 |
|--------|------|
| `window_bg` | 窗口清屏 |
| `surface` | 控件/列表底 |
| `surface_alt` | 表头、次级底 |
| `text` | 正文 |
| `text_muted` | 占位、次要文字 |
| `text_on_accent` | 选中/主按钮上的反白字 |
| `accent` | 主色 |
| `accent_hover` | 主色悬停 |
| `accent_pressed` | 主色按下 |
| `accent_soft` | 行 hover、浅强调底 |
| `border` | 普通边框 |
| `border_focus` | 聚焦边框 |
| `divider` | 行分隔、表头底线 |
| `selection` | 文本选区（可含 alpha） |
| `scroll_track` / `scroll_thumb` | 滚动条 |
| `glyph` | checkbox 勾、下拉箭头等 |

### 字体

| Token | 用途 |
|--------|------|
| `font_ui` | 默认 UI 字体名 |
| `font_size` | 默认字号 |
| `font_size_sm` | 次要/表头略小 |

内置 Light 的色值对齐**当前**硬编码观感；Dark 成对提供。缺省保证 BuiltIn Light 始终可用。

## YAML 格式

文件示例：`themes/dark.yaml`

```yaml
name: dark
colors:
  window_bg: "#1e1e1e"
  surface: "#2d2d2d"
  surface_alt: "#252525"
  text: "#e8e8e8"
  text_muted: "#9a9a9a"
  text_on_accent: "#ffffff"
  accent: "#4c8bf5"
  accent_hover: "#5d97f7"
  accent_pressed: "#3a7ae0"
  accent_soft: "#2a3a50"
  border: "#555555"
  border_focus: "#4c8bf5"
  divider: "#404040"
  selection: "#4c8bf588"
  scroll_track: "#3a3a3a"
  scroll_thumb: "#888888"
  glyph: "#4c8bf5"
fonts:
  ui: "Microsoft YaHei UI"
  size: 14
  size_sm: 13
```

规则：

- 色值：`#RRGGBB` 或 `#RRGGBBAA`（末两位为 alpha）。
- 加载时**按字段合并**：非法/缺省字段跳过，保留目标主题已有值。
- 无 `name` 或整文件解析失败 → 不注册，返回 `false`。

## 公共 API

```cpp
namespace auralite::ui {

struct ThemeTokens { /* colors + fonts above */ };

class Theme {
 public:
  static const ThemeTokens& Active();
  static std::string ActiveName();

  static void RegisterBuiltInLight();
  static void RegisterBuiltInDark();  // 或仅 YAML 提供 dark
  static bool RegisterFromFile(const std::string& path);
  static bool RegisterFromDir(const std::string& dir);

  static bool SetActive(const std::string& name);

  using InvalidateSink = std::function<void()>;
  static void AddInvalidateSink(InvalidateSink fn);
  static void RemoveInvalidateSink(/* 实现期定：句柄或 Window* */);
};

}  // namespace auralite::ui
```

启动建议：

1. `RegisterBuiltInLight()`（必要时 BuiltIn Dark）
2. 可选 `RegisterFromDir("themes")`（YAML 可覆盖同名内置）
3. `SetActive("light")`

UI 树 YAML 根级可选 `theme: dark`：加载时 `SetActive`。

## 全局默认 vs 控件覆盖

| 层级 | 行为 |
|------|------|
| 全局 Theme | 所有未覆盖控件的默认色/字体 |
| 控件覆盖 | 稀疏、可选；**有值用覆盖，否则回落 Active tokens** |

第一版覆盖范围（与现有 API 对齐并略补）：

- 已有：`font_size(...)` 等局部字号
- 补齐少量可选色（按控件需要）：例如 `Button` 可设自定义底色族；未设则用 `accent` / `accent_hover` / `accent_pressed`
- **不**为每个 token 在每个控件上做全套 setter；只在确有产品需求的控件上加

YAML 控件树属性（可选、二期也可）：`font_size: 16` 已有则继续；颜色覆盖仅当实现简单时再加，不阻塞主题主线。

## 控件迁移约定

- `Paint` 一律经 `Theme::Active()` + 本地覆盖解析颜色/字体。
- 滚动条：内部读 `Active()`（少改 `Paint` 签名）。
- `Window::OnPaint` 清屏用 `window_bg`。
- 禁止在业务绘制路径新增裸 `ColorF::FromRgb` / 硬编码字体名；BuiltIn 默认值集中在 `theme` 实现文件。

全量范围：`auralite/ui` 下当前所有硬编码色/字体的源文件（button、label、text_field/area、checkbox/radio/switch、combo、tab、slider、progress、lists、tree、scrollbars、list_columns、window 等）。

## Gallery

- 附带 `themes/light.yaml`、`themes/dark.yaml`（或 BuiltIn + 仅 dark 文件），构建时复制到 exe 旁。
- 提供切换 Light/Dark 的按钮或菜单，验证全控件跟肤。

## 验收

1. gallery 切换主题后，窗口底、表单、列表/树、滚动条、表头等视觉一致变化。
2. 修改 YAML 色值并重新加载/重启后可见差异。
3. 除 Theme BuiltIn 定义处外，`auralite/ui/**/*.cpp` 绘制路径无散落业务 `FromRgb` / 硬编码 `Microsoft YaHei UI`。
4. 未设覆盖的控件完全跟肤；设了 `font_size`/自定义色的控件保持覆盖。
5. Debug 构建 `auralite_ui` + `ui_gallery` 通过。

## 实现顺序（供计划拆分）

1. `ThemeTokens` + BuiltIn Light/Dark + `SetActive` + Invalidate sink  
2. YAML 加载 / `#RRGGBB(AA)` 解析 / `RegisterFromFile|Dir`  
3. 全量控件迁移到 token + 覆盖回落  
4. gallery 主题文件与切换 UI  
5. 检索验收 + README 简述
