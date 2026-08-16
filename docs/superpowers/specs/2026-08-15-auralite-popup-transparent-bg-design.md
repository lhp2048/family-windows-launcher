# AuraLite Popup 透明底 + YAML `bg` 设计

**日期:** 2026-08-15  
**状态:** 已定稿（用户审阅通过）  
**范围:** `auralite::ui`（AuraLite）；修正 Popup 菜单视觉；Family Shell 迁移不在本轮  

**关联:** 修订 [`2026-08-15-auralite-popup-menu-design.md`](./2026-08-15-auralite-popup-menu-design.md) §4.1「客户区背景用 Theme `surface`」——**本 spec 覆盖该条**。

## 1. 目标

- 弹出菜单窗口：**未绘制区域**对桌面/主窗**逐像素透明**。
- 内容区背景色可由 **YAML 根（及任意节点）`bg`** 显式定义。
- **未写 `bg`**：不铺面板底，只保留控件自身绘制（与「缺省 b」一致）。

## 2. 已确认决策

| 项 | 选择 |
|----|------|
| 背景定义 | **B**：YAML `bg: "#RRGGBB"` / `"#RRGGBBAA"`（`ParseColorHex`） |
| 透明实现 | **逐像素 alpha**（`WS_EX_LAYERED` + `UpdateLayeredWindow`，非色键） |
| 缺省无 `bg` | **不铺** Theme `surface`；仅控件不透明像素可见 |
| 主窗口 | **不变**（仍 HWND RT + `window_bg` Clear） |

## 3. 行为

```
Popup OnPaint（示意）
  Clear(0,0,0,0)
  Layout root → 整客户区
  root->Paint：
    若节点有 bg → FillRect(bounds, bg)   // 仅该节点矩形
    再画子树 / 控件自绘
  将预乘 alpha 位图 UpdateLayeredWindow 到 HWND
```

- 窗口外沿、padding 空隙、未设 `bg` 的容器空隙：**alpha=0**，透出后面。
- 子菜单每一层 Popup 同样规则。
- Combo 同窗 `SetPopup`：**不在本轮**改分层（仍旧路径）。

## 4. API / 声明式

### 4.1 `Node::bg`

- `Node& bg(const ColorF& c)`；`std::optional<ColorF> bg()`。
- 默认 `Node::Paint`：**若有 `bg_`，先 `FillRect(bounds_, *bg_)`**，再递归子节点（现有子类 `Paint` 若完全覆盖且不调基类，需在自绘前同样尊重 `bg_`，或布局容器统一走基类路径）。
- 覆盖面：至少 **Column / Row / Tile / Absolute**（菜单根常用）；其它容器若走 `Node::Paint` 自动获得。

### 4.2 YAML / DSL

- 通用 props：`bg: "#RRGGBB"` 或 `"#RRGGBBAA"`（与 Theme 色法一致）。
- DSL：`Column().bg(...)` 等同。
- Gallery `popup_menu.yaml`：根 `Column` **可**示例带 `bg`；另可保留无 `bg` 用例验证纯控件悬浮。

示例：

```yaml
Column:
  bg: "#F2F4F8E6"   # 可选；省略则无面板
  padding: [6, 4, 6, 4]
  spacing: 2
  children:
    - Button: { text: "Refresh status", width: hug, on_click: refresh }
```

### 4.3 Popup 绘制路径

- `Window::CreatePopup`：加 `WS_EX_LAYERED`（保留 `TOOLWINDOW` / `TOPMOST` 策略）。
- Popup 模式 **不再** `Clear(Theme::surface)`；改为透明清屏 + 分层提交。
- `Canvas`：Popup 使用**带 alpha 的离屏目标**（预乘 BGRA）→ `UpdateLayeredWindow`；普通窗继续 HWND RT。实现可放在 `Canvas` 的 popup/layered 模式或 `Window` 内封装，对外 `BeginDraw`/`EndDraw`/`Fill*` 语义不变。

## 5. 非目标

- 主窗客户区透明 / Aero 玻璃。
- 色键（`LWA_COLORKEY`）作为正式方案。
- 强制 Popup 使用 Theme `surface` 铺满客户区。
- Shell 任务条菜单迁移。
- 阴影 / 圆角裁剪窗口外形（可后续用同一 alpha 路径加）。

## 6. 验收

1. 无 `bg` 的 popup：仅控件（及 Submenu 行）可见，控件外透出 gallery 主窗。
2. 根 `bg: "#FFFFFFFF"`：内容 bounds 内有不透明底；窗口若仍等于内容尺寸，外缘无额外白边。
3. `bg` 带 AA：面板半透明，后面主窗隐约可见。
4. 子菜单第二层同样透明规则。
5. `login_demo` / 普通 `Window` 外观与分层无关、无回归。
6. Esc / 外点关闭行为不变。

## 7. 风险与注意

- HWND D2D RT **不能**直接得到桌面级 per-pixel 透明；必须分层提交，避免只改 Clear alpha 却看起来「仍不透」。
- 预乘 alpha 与 D2D `Clear`/文字 ClearType：分层目标上文字宜灰度/不依赖 ClearType 对透明底的脏边；实现时选合适 `DWRITE`/`D2D` 文本模式。
- Hit-test：透明像素仍属 HWND 矩形；点击「空隙」仍算点在 popup 上（与系统菜单常见行为一致）。若未来要「点穿」，另开需求。
