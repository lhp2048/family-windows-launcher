# Family Shell（family_win_desktop）

Windows 桌面替代 / 启动台（自研任务条 + 应用面板 + 设置 + 应用管控）。普通模式可保留 explorer。

**当前功能与模块说明 → [docs/CURRENT.md](docs/CURRENT.md)**（以该文档为准）

## 目录

| 路径 | 说明 |
|------|------|
| `REQ-win-desktop.txt` | 原始需求 |
| `docs/CURRENT.md` | **功能现状 / 验收索引** |
| `docs/specs/` | 早期设计说明 |
| `docs/plans/` | 早期实现计划 |
| `docs/superpowers/specs/` | 分功能设计（近期） |
| `docs/superpowers/plans/` | 分功能实现计划 |
| `prototype/` | HTML 交互原型（含日历） |
| `src/FamilyShell.Core/` | 配置 / 密码 / Win32 桌面控制 / 管控逻辑 |
| `src/FamilyShell.App/` | Win32 + MxUI 宿主（可运行） |
| `3rd-party/MxUI/` | UI 库（submodule） |
| `scripts/build.ps1` | MSBuild 编译（Debug\|x64） |
| `scripts/open_vs.ps1` | 打开解决方案 |

## 技术栈

- C++（工程 `/std:c++20`，业务以 C++11/17 习惯为主）· Win32 · MxUI（D2D）· BCrypt (PBKDF2) · VS 2022

## 构建与运行

```powershell
# 在 family_win_desktop 目录
.\scripts\build.ps1
.\src\build\x64\Debug\FamilyShell.App.exe
```

若使用 git submodule 的 MxUI：`git submodule update --init --recursive`。  
或 `.\scripts\open_vs.ps1` 后在 IDE 中生成。

改 `3rd-party/MxUI` 源码时：先编 MxUI，再跑 `build.ps1`。

## 使用提示

- 首次启动会要求设置管理密码  
- **打开设置免密**；「高级」Tab 与「关闭应用」需密码（本会话解锁高级后，「关闭应用」免密）  
- 托盘「恢复系统桌面 / 退出」需密码  
- 关闭主窗口会隐藏到托盘；退出请用设置「关闭应用」或托盘菜单  
- 自研任务条：可固定应用、拖动排序；点时钟打开日历  
- 应用面板：常用 / 系统 / 自定义；自定义可添加 `.exe` / `.lnk`（含 WindowsApps，启动走包激活）  
- 若桌面状态异常：托盘 → 恢复系统桌面，或删 `%AppData%\FamilyShell\dirty.flag` 后重启程序  

## 近期能力（摘要）

- 任务栏固定（`taskbarPins`）+ 拖动排序 + 商店应用启动/窗口关联  
- 日历弹层（农历/节气）  
- 自定义应用 Tab + 添加对话框  
- 设置常规/高级 Tab；底部「关闭应用」  
- 应用时长管控与蒙版  

详见 [docs/CURRENT.md](docs/CURRENT.md)。
