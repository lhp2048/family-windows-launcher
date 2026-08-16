# AuraLite 自绘弹出菜单（PopupHost）设计

**日期:** 2026-08-15  
**状态:** 已定稿（用户确认：YAML=B、宿主=独立 WS_POPUP、首版含子菜单、方案 A）  
**范围:** `auralite::ui`（AuraLite `master`）；Family Shell 迁移另开一轮  

## 1. 目标

用**独立无边框弹出窗口**承载任意声明式控件树，替代系统 `TrackPopupMenu`，以支持 Theme 颜色、布局与尺寸，并支持多层子菜单。

## 2. 已确认决策

| 项 | 选择 |
|----|------|
| 内容模型 | **B**：弹出内容 = 任意 YAML / DSL 控件树（非仅 MenuItem 列表） |
| 宿主 | **独立 `WS_POPUP` HWND**（非同窗 `SetPopup`） |
| 子菜单 | **首版要做**（多层弹出栈） |
| 实现路线 | **方案 A**：`PopupWindow` + `PopupHost` 栈 + 薄控件 `Submenu` |

## 3. 架构

```
YAML / dsl
    │
    ▼
ViewFactory（既有） ──► Node 树（Column / Button / Submenu / …）
    │
    ▼
PopupHost（栈）
    ├─ level 0: PopupWindow (WS_POPUP) + root Node
    └─ level N: PopupWindow + Submenu.content 树
         ▲
         │ Push：锚点屏幕矩形右侧（不够则左侧），夹逼工作区
         │ Dismiss：Esc / 失焦 / 点到所有 popup 外 → 整栈；
         │         也可 DismissFrom(level) 只收子层
```

与同窗 `Window::SetPopup`（Combo）**并存**：下拉仍用 SetPopup；右键/菜单式弹出用 PopupHost。

## 4. 类型与 API

### 4.1 `PopupWindow`

- 基于现有 `Window`（创建样式改为 `WS_POPUP`，扩展 `WS_EX_TOOLWINDOW`；是否 `TOPMOST` 实现时按激活/失焦表现决定）。
- `set_quit_on_close(false)`；无标题栏；客户区背景：**已被** [`2026-08-15-auralite-popup-transparent-bg-design.md`](./2026-08-15-auralite-popup-transparent-bg-design.md) **覆盖**（分层透明 + 可选 YAML `bg`；不再整窗铺 Theme `surface`）。
- 尺寸：按根节点 `Measure` 结果 Resize；可选 `min_width`。
- 不抢全局消息循环：挂在已有 `MessageLoopForUI` 上（与其它 `Window` 相同）。

### 4.2 `PopupHost`

建议**显式实例**（非隐藏全局单例；`Show` 期间可设线程局部 current 供 `Submenu` 使用）：

```text
Show(HWND owner, POINT screen, std::unique_ptr<Node> root)
ShowFromYaml(HWND owner, POINT screen, yaml, HandlerMap)
Push(const RectF& anchor_screen, std::unique_ptr<Node> root)   // 子菜单
Dismiss()                 // 清空整栈
DismissFrom(size_t level) // 关闭 level 及以上
bool is_open() const
```

行为约定：

- 新 `Show` 若已有栈：先 `Dismiss()` 再开。
- Owner 销毁：整栈关闭（`alive` / `WM_DESTROY` 挂钩）。
- 点击所有 popup 客户区外（含其它应用）或 owner/popup 失焦导致菜单应关闭时：`Dismiss()` 整栈。
- Esc：**只关闭最上层**；若已是 level 0，则整栈关闭。
- `PopupHost` API 用**显式实例**（非隐式进程单例）；Demo 可持有一个成员。`Submenu` 通过 `PopupHost::Bind` / 线程局部「当前栈」在 `Show` 期间可访问。

### 4.3 `Submenu`（薄控件）

- 外观：一行触发器（文案 + 可选 ›），Theme 色，hover 高亮（可复用 Button hover 或浅底）。
- 属性：`text`；`content`（子 Node，YAML 嵌套 map）；可选 `open_on_hover`（默认 true）。
- 打开：将触发器 bounds 转为屏幕坐标，调用 `PopupHost::Push`。
- 移入更深子层时保留本层；移回父层其它项时可 `DismissFrom(本层+1)`。

### 4.4 与命令回调

- 继续用现有 `on_click: name` → `HandlerMap`。
- **约定：** 菜单项 handler 执行后由业务或包装调用 `PopupHost::Dismiss()`；提供辅助 `WrapDismiss(handler)` 可选。
- 首版**不强制**专用 `MenuItem`；推荐 YAML 里用 `Button` + `width: hug` + Theme。

## 5. YAML 示例

```yaml
Column:
  padding: [6, 4, 6, 4]
  spacing: 2
  children:
    - Button: { text: 终端, width: hug, on_click: terminal }
    - Button: { text: 应用中心, width: hug, on_click: apps }
    - Submenu:
        text: 更多
        content:
          Column:
            padding: 4
            children:
              - Button: { text: 关于, width: hug, on_click: about }
```

代码等价：`ViewFactory` 建树 + `PopupHost::Show(owner, pt, root)`。

## 6. 定位与尺寸

- 根菜单：以 `screen` 为左上优先；若超出工作区则向左/上翻，保证可见。
- 子菜单：锚点行右侧对齐；右侧不够则左侧；垂直与锚点顶对齐并夹逼。
- 内容过高：首版可简单夹高度 + 内部 `ScrollView`（若 YAML 包了）；不强制自动包 Scroll。

## 7. 工厂 / DSL / 文档

- `ViewFactory` 注册 `Submenu`。
- `dsl::Submenu().text(...).content(...)`（content 接 `unique_ptr<Node>` 或 builder）。
- README：标明新菜单路径；旧 `ContextMenu`（`TrackPopupMenu`）标为 **legacy**，暂不删除。
- Gallery / smoke：右键演示多层 YAML 菜单。

## 8. 非目标（本轮）

- Family Shell 任务条/应用窗替换（另开迁移）
- YAML 热重载、打开/关闭动画
- 强制统一 MenuItem 皮肤组件（可后续加）
- 改 Combo 的 `SetPopup` 路径
- 无障碍完整套件（键盘：Esc + 方向键可第二迭代；首版至少 Esc + 鼠标）

## 9. 完成定义

1. `PopupWindow` + `PopupHost` 可 Show / Push / Dismiss，点外部与 Esc 行为符合 §4.2。  
2. YAML + DSL 可描述含 `Submenu` 的任意内容树并弹出。  
3. Theme 切换后弹出内容颜色跟随（与现有控件一致）。  
4. Demo（gallery 或专用）可手测两层菜单。  
5. README 更新；legacy `ContextMenu` 说明保留。  

## 10. 风险与注意

- 多层 HWND 的激活/失焦顺序：关闭逻辑以「点击是否命中栈内任一 popup」为准，避免误关。  
- MSVC / 消息循环：不新建第二套 `Application::Run`；popup 与 Shell 共用现有 UI loop。  
- `Submenu` 需能拿到 `PopupHost`（线程局部 / `Window` 关联 / 显式 BindHost）。
