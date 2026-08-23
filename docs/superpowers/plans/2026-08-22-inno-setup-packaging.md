# Inno Setup 打包 Implementation Plan

> **For agentic workers:** Implement task-by-task; checkbox steps for tracking.

**Goal:** 用 `pack.ps1` + Inno Setup 产出当前用户安装包。

**Architecture:** Release|x64 编译 → `dist/stage` 暂存 exe → ISCC 编译 `installer/FamilyShell.iss`；中文语言文件随仓库；VC++ 缺失时引导下载。

**Tech Stack:** PowerShell, MSBuild, Inno Setup 6

## Global Constraints

- 当前用户安装，`PrivilegesRequired=lowest`
- 不删 `%AppData%\FamilyShell`
- 不内嵌 VC++ redist；不签名
- 中文 `.isl` 放仓库内

---

### Task 1: installer 脚本与语言文件

**Files:**
- Create: `installer/FamilyShell.iss`
- Create: `installer/languages/ChineseSimplified.isl`（官方拷贝）

- [ ] Step 1: 下载/写入简体中文 isl
- [ ] Step 2: 写 `.iss`（AppId、本地目录、桌面可选、VC 检测 Code）
- [ ] Step 3: 用已有或临时 stage 试跑 ISCC 验证语法

### Task 2: pack.ps1 + gitignore + README

**Files:**
- Create: `scripts/pack.ps1`
- Modify: `.gitignore`, `README.md`
- Modify: design status → 已实现

- [ ] Step 1: `pack.ps1` Release 构建、stage、调 ISCC、`-Version`
- [ ] Step 2: ignore `dist/`
- [ ] Step 3: README 打包小节
- [ ] Step 4: 跑通 `pack.ps1`，确认 `dist\FamilyShell-Setup-*.exe`
