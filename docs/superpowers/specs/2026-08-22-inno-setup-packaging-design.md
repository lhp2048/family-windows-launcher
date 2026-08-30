# Inno Setup 当前用户安装包设计

**日期:** 2026-08-22  
**状态:** 已实现  
**方案:** B — `pack.ps1` + `.iss`

## 目标

一条命令产出可分发的 Windows 安装包（Inno Setup），安装到**当前用户**，无需管理员。

## 决策摘要

| 项 | 选择 |
|----|------|
| 安装范围 | 当前用户（`PrivilegesRequired=lowest`） |
| 安装目录 | `{localappdata}\Programs\Family Shell\` |
| 快捷方式 | 开始菜单必有；桌面可选 |
| VC++ 运行库 | 安装结束检测；缺失则打开微软下载页（不内嵌） |
| 卸载 | 可卸载；**不删除** `%AppData%\FamilyShell` 用户数据 |
| 签名 / 自启勾选 / MSI | 本版不做 |

## 产物与路径

| 路径 | 说明 |
|------|------|
| `installer/FamilyShell.iss` | Inno 脚本 |
| `installer/languages/ChineseSimplified.isl` | 简体中文语言文件（随仓库提供，不依赖本机 Inno 是否装了语言包） |
| `scripts/pack.ps1` | Release 编译 → 暂存 → 调 ISCC |
| `dist/stage/` | 打包暂存（exe 等；gitignore） |
| `dist/FamilyShell-Setup-<version>.exe` | 最终安装包（gitignore） |
| `dist/FamilyShell-Portable-<version>.zip` | 绿色版：解压即用（含 `README.txt`；gitignore） |

版本默认 **yy.Mdd.hhmm**（如 `26.829.0931`，与门户 zip / `REQ.txt` 一致，打包时自动生成）；可由 `pack.ps1 -Version ...` 覆盖；写入 Inno 的 `AppVersion` / 输出文件名。

## 打包流程（`pack.ps1`）

1. 结束正在运行的 `FamilyShell.App`（避免锁文件）
2. MSBuild MxUI：`Mx.Base` / `mx_d2d` / `mx_ui` → **Release \| x64**（产出 `lib\x64\Release\`）
3. MSBuild `FamilyShell.sln`：**Release \| x64**
4. 确认 `src/build/x64/Release/FamilyShell.App.exe` 存在
5. 清空并填充 `dist/stage/`：仅复制安装所需文件（当前为单 exe；无旁路 dll 则只拷 exe）
6. 定位 `ISCC.exe`（常见安装路径 / `PATH`）；找不到则报错并提示安装 [Inno Setup 6](https://jrsoftware.org/isinfo.php)（**不要求**本机 Languages 里有中文）
7. 以 `/DMyAppVersion=...` 等定义编译 `FamilyShell.iss`
8. 输出路径打印到控制台

语言文件来源：从 [jrsoftware/issrc](https://github.com/jrsoftware/issrc) 的 `Files/Languages/ChineseSimplified.isl` 拷入仓库并固定版本；后续若 Inno 大版本升级再同步。

不修改现有 `scripts/build.ps1` 的 Debug 默认行为；发版走 `pack.ps1`。

## 安装行为（`.iss`）

- **AppName:** Family Shell  
- **AppId:** 固定 GUID，保证升级/卸载同一产品  
- **默认目录:** `{localappdata}\Programs\Family Shell`  
- **语言:** 简体中文（`.iss` 用相对路径引用仓库内 `languages\ChineseSimplified.isl`；本机 Inno 未装中文包也能编过）  
- **前提:** 只需本机有 **Inno Setup 6 编译器（ISCC）**；语言文件不依赖安装器自带 Languages 目录  
- **任务:** `desktopicon`（可选桌面快捷方式）  
- **开始菜单:** 程序快捷方式 + 卸载项  
- **安装后:** 可选「立即运行」（默认勾选可接受）  
- **[Code] VC++ 检测:** 查常见 VC++ 2015–2022 x64 运行库注册表键；若缺失，`MsgBox` 提示后 `ShellExec` 打开  
  `https://aka.ms/vs/17/release/vc_redist.x64.exe`  
- **升级:** 同 AppId 覆盖安装；不强制杀进程以外的复杂迁移（可选：安装前尝试结束旧进程）

## 明确不包含（本版）

- 代码签名  
- 内嵌 / 静默安装 VC++ redist  
- 安装向导里的「开机自启」（程序内设置已有）  
- Debug 配置打包、x86  
- WebView2 运行库（当前 UI 为 MxUI，无 Evergreen 硬依赖）

## 文档

- `README.md` 增加「打包」小节：安装 Inno Setup 6、`.\scripts\pack.ps1`、产物路径、VC++ 提示说明

## 验收

1. 本机已装 Inno Setup 6 时，`pack.ps1` 成功生成 `dist\FamilyShell-Setup-*.exe`  
2. 未装 Inno 时，脚本失败信息可读且含下载指引  
3. 干净用户（或另开账户）运行安装包：装到 LocalAppData、开始菜单有项、勾选桌面则有桌面图标  
4. 卸载后程序目录与快捷方式清除；`%AppData%\FamilyShell` 仍在  
5. 无 VC++ 时安装结束弹出引导并打开下载页（可用虚拟机或临时改检测逻辑抽测）
