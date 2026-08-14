# Family Shell v1 Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans or superpowers:subagent-driven-development. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Ship a runnable Windows desktop shell (normal mode): hide icons/taskbar, black wallpaper, disable desktop context menu, bottommost launcher with clock/shortcuts/settings, password-gated settings/restore/exit, autostart.

**Architecture:** `FamilyShell.Core` static library owns config/auth/Win32. `FamilyShell.App` is an unpackaged Win32 + WebView2 host loading local UI (from prototype), calling Core via a small native bridge. WinUI 3 XAML pages remain a later swap-in; Core APIs stay identical.

**Tech Stack:** C++17, Win32, BCrypt (PBKDF2), WebView2, VS 2022 / MSBuild, x64.

## Global Constraints

- v1 normal mode only (keep explorer); no enhanced/shell-replace mode
- Config: `%AppData%\FamilyShell\config.json`
- Password: salt + PBKDF2-HMAC-SHA256 via Windows CNG; no plaintext
- Taskbar hide: `Shell_TrayWnd` + all `Shell_SecondaryTrayWnd`; reapply on timer; restore must work
- Docs/code live under `family_win_desktop/`
- No git commits unless user asks (repo root may lack `.git`)

## File map

| Path | Role |
|------|------|
| `src/FamilyShell.Core/include/family_shell/*.h` | Public API |
| `src/FamilyShell.Core/src/*.cpp` | Implementations |
| `src/FamilyShell.Core/tests/*` | Core unit/smoke tests |
| `src/FamilyShell.App/*` | Win32+WebView2 host |
| `src/FamilyShell.App/assets/ui/*` | Launcher/settings HTML UI |
| `docs/plans/2026-08-11-family-shell-impl.md` | This plan |

---

### Task 1: ConfigStore JSON load/save

**Files:**
- Modify: `src/FamilyShell.Core/src/config_store.cpp`
- Modify: `src/FamilyShell.Core/include/family_shell/config_store.h` (if needed)
- Create: `src/FamilyShell.Core/tests/test_config_store.cpp`

**Produces:** `ConfigStore::load/save/defaultConfigPath/loadDirtyFlag/saveDirtyFlag` working for the schema in the design spec.

- [ ] **Step 1:** Implement minimal JSON encode/decode for `AppConfig` (hand-rolled or tiny helper in same cpp; no new package manager dep).
- [ ] **Step 2:** Ensure directory `%AppData%\FamilyShell` is created on save; dirty flag file `state.json` or sibling `dirty.flag`.
- [ ] **Step 3:** Add console test that save→load roundtrips defaults + one shortcut.
- [ ] **Step 4:** Build Core + test with MSBuild/CMake and run.

---

### Task 2: AuthService (PBKDF2)

**Files:**
- Modify: `src/FamilyShell.Core/src/auth_service.cpp`
- Create: `src/FamilyShell.Core/tests/test_auth_service.cpp`

**Produces:** `hasPassword/setPassword/verify/changePassword`; `resetPasswordAsAdmin` checks elevation then sets.

- [ ] **Step 1:** Implement salt (16+ bytes random) + PBKDF2-HMAC-SHA256 (e.g. 100k iterations) via `BCrypt*`; store hex/base64 in config strings.
- [ ] **Step 2:** `verify` constant-time compare of hashes.
- [ ] **Step 3:** Test set→verify ok, wrong password fails, changePassword works.
- [ ] **Step 4:** Build and run tests.

---

### Task 3: Wallpaper + Autostart

**Files:**
- Modify: `src/FamilyShell.Core/src/wallpaper.cpp`
- Modify: `src/FamilyShell.Core/src/autostart.cpp`
- Create: `src/FamilyShell.Core/tests/test_autostart.cpp` (registry readback)

**Produces:** solid black wallpaper with restore; HKCU Run `FamilyShell`.

- [ ] **Step 1:** Wallpaper: remember previous wallpaper path + color; apply black; restore.
- [ ] **Step 2:** Autostart: set/clear `HKCU\Software\Microsoft\Windows\CurrentVersion\Run\FamilyShell`.
- [ ] **Step 3:** Test autostart enable/disable roundtrip (skip wallpaper automated if interactive-only).

---

### Task 4: Win32Desktop (icons, taskbar, context, Z-order)

**Files:**
- Modify: `src/FamilyShell.Core/src/win32_desktop.cpp`
- Modify: `src/FamilyShell.Core/include/family_shell/win32_desktop.h` as needed

**Produces:** hide/show desktop icons; hide/show primary+secondary taskbars; optional work-area adjust; reapplyTaskbarHidden; sendWindowToBottom; disableDesktopContextMenu (subclass or WH_MOUSE reversible); restoreAll.

- [ ] **Step 1:** Implement icon hide via Progman/WorkerW → SHELLDLL_DefView → SysListView32.
- [ ] **Step 2:** Implement taskbar hide + enum secondary trays + reapply.
- [ ] **Step 3:** Implement sendWindowToBottom with `SetWindowPos(HWND_BOTTOM, ...)`.
- [ ] **Step 4:** Implement reversible desktop context disable.
- [ ] **Step 5:** Manual smoke: small test exe toggles each API (document in README).

---

### Task 5: DesktopShellService orchestration

**Files:**
- Modify: `src/FamilyShell.Core/src/desktop_shell_service.cpp`

**Produces:** `initialize` (load config, heal dirty→restore then reapply), `applyFromConfig`, `restoreSystemDesktop`, `shutdown` honoring `restoreOnExit`.

- [ ] **Step 1:** Wire config flags to Win32/Wallpaper/Autostart.
- [ ] **Step 2:** Set dirty flag while applied; clear after clean restore.
- [ ] **Step 3:** Smoke via test harness.

---

### Task 6: App host (Win32 + WebView2) + UI assets

**Files:**
- Create: `src/FamilyShell.App/main.cpp`, `app_window.*`, `bridge.*`, `FamilyShell.App.vcxproj`
- Create: `src/FamilyShell.App/assets/ui/` (from prototype, add `chrome.webview.hostObjects` or postMessage bridge)
- Modify: `src/FamilyShell.sln` to include App

**Produces:** Bottommost fullscreen window; WebView UI; bridge methods: getConfig, setConfig (auth), verifyPassword, restoreDesktop, exitApp, launchShortcut, pickShortcut.

- [ ] **Step 1:** Create Win32 window class, fullscreen, `HWND_BOTTOM`, dark.
- [ ] **Step 2:** Embed WebView2, navigate to `assets/ui/index.html`.
- [ ] **Step 3:** Port prototype; wire password + settings to Core.
- [ ] **Step 4:** Tray icon with Open / Settings / Restore / Exit (last three auth-gated).
- [ ] **Step 5:** First-run set-password flow; timer reapply taskbar every 2–3s when enabled.
- [ ] **Step 6:** Build, run, manual checklist from design §11.

---

### Task 7: Packaging notes

**Files:**
- Modify: `family_win_desktop/README.md`

- [ ] **Step 1:** Document build steps (VS / msbuild), WebView2 Evergreen dependency, how to restore desktop if stuck.
- [ ] **Step 2:** Note WinUI 3 XAML as optional future UI replacement.

---

## Spec coverage check

| Spec item | Task |
|-----------|------|
| Hide icons / taskbar / black bg / disable context | 3–4 |
| Bottommost launcher window | 6 |
| Settings toggles | 5–6 |
| Autostart | 3, 5 |
| Password gate | 2, 6 |
| No enhanced mode | Global |
| Taskbar reapply reliability | 4, 6 |
| Dirty-flag heal | 5 |

## Execution

User requested start now → **inline execution** in this session (executing-plans), beginning Task 1.
