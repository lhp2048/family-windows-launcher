# AuraLite Phase 1 Implementation Plan

> **SUPERSEDED** by `docs/superpowers/plans/2026-08-14-auralite-d2d-only-roadmap.md`  
> 新阶段一要求：**全部自绘控件 D2D 化，移除 GDI+**。本文仅作历史记录。

> **For agentic workers:** Implement task-by-task on `master`.

**Goal:** Ship CMake + Direct2D `auralite::Canvas` + minimal HWND demo proving GPU text/shapes and DPI.

**Architecture:** New `auralite` D2D canvas module beside legacy GDI+/Views. Legacy `library.sln` stays for reference; Phase 1 does not rewrite view_framework onto D2D yet.

**Tech Stack:** CMake 3.20+, C++20, Direct2D, DirectWrite, Win32, VS2022.

## Global Constraints

- Branch: `master` only (not `1.x`)
- Language: C++20
- Platform: Windows (Win7+ D2D 1.0 APIs OK; demo DPI-aware)
- Namespace: `auralite` for new APIs

---

### Task 1: CMake skeleton
- [ ] Root `CMakeLists.txt`, `cmake/` helpers
- [ ] Targets: `auralite_d2d`, `d2d_demo`

### Task 2: Direct2D Canvas
- [ ] `auralite/canvas.h` / `canvas_d2d.cpp`
- [ ] Clear / FillRect / FillRoundedRect / DrawText / Resize / Begin-EndDraw

### Task 3: Demo
- [ ] `examples/d2d_demo/main.cpp` — HWND + PerMonitorV2 + paint loop

### Task 4: Docs + verify
- [ ] README Phase 1 build steps
- [ ] Configure & build with CMake, run demo
