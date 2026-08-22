# 自定义添加应用 Implementation Plan

**Goal:** 应用面板增加「自定义」Tab 与添加/编辑对话框；「全部」改名「系统」。

**Spec:** `docs/superpowers/specs/2026-08-22-custom-apps-design.md`

## Tasks

### Task 1: Config `customApps`
- Modify `config.h`, `json_util.cpp`, `test_core.cpp`

### Task 2: Add/Edit dialog
- Create `ui/add_app_dialog.h` / `.cpp`（名称、路径、浏览、加入常用）

### Task 3: Apps window UI
- Tabs：常用 | 系统 | 自定义；自定义头部「添加」；空白右键；项右键编辑/删除

### Task 4: main.cpp bridge
- Tab 数据源、CRUD、勾选常用、删除同步 favorites/pins

改完执行 `scripts/build.ps1`。
