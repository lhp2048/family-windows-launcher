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
| `scripts/pack.ps1` | Release 编译 + Inno 安装包 |
| `scripts/open_vs.ps1` | 打开解决方案 |
| `installer/` | Inno Setup 脚本与中文语言文件 |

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

## 打包

本机需已安装 [Inno Setup 6](https://jrsoftware.org/isinfo.php)（有 `ISCC.exe` 即可；中文语言文件已放在仓库 `installer/languages/`，不必装 Inno 中文包）。仅打绿色版时可 `-SkipInstaller`。

```powershell
# 推荐（绕过本机 ExecutionPolicy，不改系统设置）
.\scripts\pack.cmd
.\scripts\pack.cmd -SkipInstaller   # 只要绿色 zip
.\scripts\pack.cmd -SkipPortable    # 只要安装包
# 版本默认 yy.Mdd.hhmm（如 26.829.0931，与门户 zip 一致）；可手动覆盖：
.\scripts\pack.cmd -Version 26.829.0931

# 或显式 Bypass
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\pack.ps1 -SkipInstaller
```

若直接跑 `.\scripts\pack.ps1` 报「禁止运行脚本」，用上面的 `pack.cmd` / `Bypass` 即可。

产物：

| 文件 | 说明 |
|------|------|
| `dist\FamilyShell-Setup-<version>.exe` | 安装包（当前用户 → `%LocalAppData%\Programs\Family Shell`） |
| `dist\FamilyShell-Portable-<version>.zip` | 绿色版（解压运行；配置仍在 `%AppData%\FamilyShell`） |

目标机若缺少 VC++ 2015–2022 x64 运行库：安装包结束会提示下载；绿色版见 zip 内 `README.txt`。

## 使用提示

- 首次启动会要求设置管理密码  
- **打开设置免密**；「高级」Tab 与「关闭应用」需密码（本会话解锁高级后，「关闭应用」免密）  
- 托盘「恢复系统桌面 / 退出」需密码  
- 关闭主窗口会隐藏到托盘；退出请用设置「关闭应用」或托盘菜单  
- 自研任务条：可固定应用、拖动排序；点时钟打开日历  
- 应用面板：常用 / 系统 / 自定义；自定义可添加 `.exe` / `.lnk`（含 WindowsApps，启动走包激活）  
- 若桌面状态异常：托盘 → 恢复系统桌面，或删 `%AppData%\FamilyShell\dirty.flag` 后重启程序  
- 日常使用请启动 **FamilyShell.Watchdog.exe**（崩溃后约 2 秒自动重启）；Release 下直接运行 `FamilyShell.App.exe` 也会自动拉起看门狗  
- Debug 开发：`FamilyShell.App.exe --watchdog` 带看门狗；不加参数则无看门狗（方便单进程调试）  
- 崩溃分析：`%AppData%\FamilyShell\crashes\` 下的 `.dmp`（用 VS 打开，需对应 PDB）；看门狗日志 `%AppData%\FamilyShell\watchdog.log`  
- 命令行分析最新 dump：`.\scripts\analyze_crash.cmd`（需已装 Windows SDK 的 `cdb.exe`）；保存报告加 `-SaveLog`  

## 近期能力（摘要）

- 任务栏固定（`taskbarPins`）+ 拖动排序 + 商店应用启动/窗口关联  
- 日历弹层（农历/节气）  
- 自定义应用 Tab + 添加对话框  
- 设置常规/高级 Tab；底部「关闭应用」  
- 应用时长管控与蒙版  

详见 [docs/CURRENT.md](docs/CURRENT.md)。
