# Family Shell（family_win_desktop）

Windows 桌面替代 / 启动台（v1：普通模式，保留 explorer）。

## 目录

| 路径 | 说明 |
|------|------|
| `REQ-win-desktop.txt` | 原始需求 |
| `docs/specs/` | 设计说明 |
| `docs/plans/` | 实现计划 |
| `prototype/` | HTML 交互原型 |
| `src/FamilyShell.Core/` | 配置 / 密码 / Win32 桌面控制 |
| `src/FamilyShell.App/` | Win32 启动台宿主（可运行） |
| `3rd-party/MxUI/` | UI 库（submodule，https://github.com/lhp2048/MxUI） |
| `scripts/build.ps1` | MSBuild 编译 |
| `scripts/open_vs.ps1` | 打开解决方案 |

## 技术栈

- C++17 · Win32 · BCrypt (PBKDF2) · VS 2022

## 构建与运行

```powershell
git clone --recurse-submodules git@github.com:lhp2048/family-windows-launcher.git
cd family-windows-launcher
.\scripts\build.ps1
.\src\build\Debug\FamilyShell.App.exe
```

`3rd-party/MxUI` 为 submodule（https://github.com/lhp2048/MxUI.git）。若已克隆未拉子模块：`git submodule update --init --recursive`。

或 `.\scripts\open_vs.ps1` 后在 IDE 中生成。

## 使用提示

- 首次启动会要求设置管理密码  
- 右下角「设置」与托盘「恢复系统桌面 / 退出」需密码  
- 关闭主窗口会隐藏到托盘；退出请用托盘菜单  
- 若桌面状态异常：托盘 → 恢复系统桌面，或删 `%AppData%\FamilyShell\dirty.flag` 后重启程序  

## 文档

- 设计：[docs/specs/2026-08-11-win-desktop-shell-design.md](docs/specs/2026-08-11-win-desktop-shell-design.md)  
- 计划：[docs/plans/2026-08-11-family-shell-impl.md](docs/plans/2026-08-11-family-shell-impl.md)
