# 应用管控 Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 实现 Family Shell 应用管控：可复用策略、应用列表套策略、约 5s 计量、超限磨砂蒙版与启动拦截、临时加时（密码）。

**Architecture:** Core 持有策略/管控关系/当日用量并 JSON 持久化；App 侧独立「应用管控」窗 + 蒙版宿主 + 5s tick；启动路径与 EnumWindows 按规范化 exe 路径匹配。

**Tech Stack:** C++11/17 Win32, MxUI, RapidJSON, FamilyShell.Core + App

## Global Constraints

- 方案 A：软蒙版，不杀/不挂起进程  
- 一应用至多一条管控；策略不含绑定  
- 未管控或开关关 = 不管  
- 默认限制方式：前台；轮询 ~5s  
- 入口均 `RequireAuth`  
- C++ 与现有工程一致；中文 UI  

## File map

| File | Role |
|------|------|
| `Core/.../usage_control.h` + `src/usage_control.cpp` | 模型、判定 blocked、计量 API |
| `config.h` / `json_util.*` / `config_store` | 持久化字段 |
| `ui/app_usage_window.h|cpp` | 独立设置窗（应用列表+策略） |
| `ui/usage_overlay.h|cpp` | 蒙版跟窗 |
| `main.cpp` | 入口、tick、启动拦截、加时 |
| `task_strip.cpp` / `settings_window.*` | 菜单与设置入口 |
| `apps_window` bridge | 启动前检查 |

---

### Task 1: Core 模型 + JSON

- [ ] 定义 `UsagePolicy`, `UsageBinding`, `UsageDayUsage`, `UsageControlState`  
- [ ] `IsBlocked`, `NormalizeExePath`, `InTimeWindow`  
- [ ] 接入 `AppConfig` + Serialize/Parse  
- [ ] Core 单测：时段/限额判定  
- [ ] Commit  

### Task 2: 独立「应用管控」窗（MxUI）

- [ ] `ShowAppUsageWindow`：两页签应用/策略  
- [ ] 搜索筛选、有策略优先、多选套策略、开关/解除、手动加路径  
- [ ] 策略 CRUD + 多时段  
- [ ] Callbacks 读写 `g_service.config()` + Save  
- [ ] Commit  

### Task 3: 入口（密码）

- [ ] 任务栏右键「应用管控」（应用设置上方）  
- [ ] 设置窗内入口  
- [ ] `RequireAuth` 后打开  
- [ ] Commit  

### Task 4: 计量 tick + 蒙版

- [ ] main 5s timer：前台/进程累加、跨日清零  
- [ ] EnumWindows 盖/撤蒙版  
- [ ] 蒙版 UI：文案 + 申请加时 → 密码 +5/15/30  
- [ ] Commit  

### Task 5: 应用面板启动拦截

- [ ] `on_launch` 前查 blocked → 提示框  
- [ ] 可申请加时后重试启动  
- [ ] Commit  

### Task 6: 联调

- [ ] Debug|x64 编译运行：套策略、超限蒙版、加时、入口解锁  
- [ ] Commit  

---

**Out of scope this plan:** UWP 身份、进程挂起、高频率跟窗  
