# AuraLite Phase 3 — Reactive + Async Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Deliver C++20 Signal/Computed one-way binding and MessageLoop-backed coroutine awaiters so `auralite::ui` demos (and later Family Shell) share one UI loop and need fewer manual `Invalidate` calls.

**Architecture:** Layer `auralite::reactive` (no HWND) + `auralite::async` (Awaiters on `MessageLoop`/`MessageLoopProxy`) + thin `auralite::ui` bind helpers. `Application::Run` becomes `MessageLoopForUI`. List binding is whole-vector replace via `Signal<std::vector<T>>` into `VirtualList`.

**Tech Stack:** C++20 coroutines, existing `message_framework` (via `AuraLite::Base`), D2D `auralite::ui`, CMake

**Spec:** `family_win_desktop/docs/superpowers/specs/2026-08-15-auralite-phase3-reactive-async-design.md`

## Global Constraints

- Code paths relative to AuraLite root: `family_win_desktop/3rd-party/AuraLite/`
- Docs/plans live under `family_win_desktop/docs/superpowers/`
- C++20 for `auralite_ui`; do not require Shell C++20 in this phase
- One-way bind + UI events only; no YAML bind expressions; no two-way helpers; no ObservableList diff
- `Signal`/`Computed` UI-thread only (Debug assert)
- `AURALITE_BUILD_LEGACY` must stay ON so `AuraLite::Base` (MessageLoop) is available to link
- Commits only when the user asks (skip commit steps unless requested)

## File map

| File | Role |
|------|------|
| `auralite/reactive/signal.h` | `Signal`, `Computed`, tracking hooks (header-heavy) |
| `auralite/reactive/observe.h` / `observe.cpp` | `Subscription`, `Observe`, batch flush |
| `auralite/async/task_lambda.h` | `Task` wrapper for `std::function<void()>` |
| `auralite/async/awaiters.h` / `awaiters.cpp` | `ResumeOnUi`, `Delay`, `RunAsync`, `SpawnUi` |
| `auralite/ui/application.cpp` | `MessageLoopForUI` run |
| `auralite/ui/node.h/.cpp` | `visible`, `OwnSubscription` |
| `auralite/ui/button.h/.cpp` | `enabled` |
| `auralite/ui/bind.h` / `bind.cpp` | `BindText` / `BindVisible` / `BindEnabled` / `BindItems` |
| `auralite/ui/window.h/.cpp` | optional generation / invalidate batch helper |
| `CMakeLists.txt` | sources, link `AuraLite::Base`, `reactive_test`, `reactive_demo` |
| `examples/reactive_test/main.cpp` | console Signal/Computed tests |
| `examples/reactive_demo/main.cpp` | WIN32 demo: bind + coroutine list load |
| `README.md` | Phase 3 section |

---

### Task 1: `auralite::reactive` — Signal / Computed / Observe

**Files:**
- Create: `auralite/reactive/detail/tracker.h`
- Create: `auralite/reactive/signal.h`
- Create: `auralite/reactive/observe.h`
- Create: `auralite/reactive/observe.cpp`
- Create: `examples/reactive_test/main.cpp`
- Modify: `CMakeLists.txt` (add `observe.cpp`, `reactive_test` exe; no Base link yet)

**Interfaces:**
- Produces:
  - `auralite::reactive::Signal<T>` with `Get()`, `Set(T)`, `Peek() const`
  - `auralite::reactive::Computed<T>` with ctor `(std::function<T()>)`, `Get()`
  - `auralite::reactive::Subscription` (movable RAII)
  - `auralite::reactive::Observe(std::function<void()> effect) -> Subscription`
  - Vector specialization policy: `Signal<std::vector<T>>::Set` **always notifies** (no `==`)

- [ ] **Step 1: Add tracker + signal headers**

`auralite/reactive/detail/tracker.h`:

```cpp
#pragma once
#include <cstdint>
#include <vector>

namespace auralite::reactive::detail {

struct ISignal {
  virtual ~ISignal() = default;
  virtual void Subscribe(class Observer*) = 0;
  virtual void Unsubscribe(class Observer*) = 0;
};

class Observer {
 public:
  virtual ~Observer() = default;
  virtual void OnDepsDirty() = 0;
  void Track(ISignal* s);
  void ClearDeps();
 private:
  std::vector<ISignal*> deps_;
};

Observer*& CurrentObserver();  // thread_local
std::uint32_t& BatchDepth();
void FlushPending();
void QueueObserver(Observer* o);

}  // namespace auralite::reactive::detail
```

`auralite/reactive/signal.h` (core sketch — implement fully in tree):

```cpp
#pragma once
#include "auralite/reactive/detail/tracker.h"
#include <functional>
#include <utility>
#include <vector>

namespace auralite::reactive {

template <typename T>
class Signal : public detail::ISignal {
 public:
  explicit Signal(T init = T{}) : value_(std::move(init)) {}
  const T& Peek() const { return value_; }
  T Get() const {
    if (auto* o = detail::CurrentObserver()) {
      o->Track(const_cast<Signal*>(this));
    }
    return value_;
  }
  void Set(T next) {
    if constexpr (requires { value_ == next; }) {
      if (value_ == next) return;
    }
    value_ = std::move(next);
    Notify();
  }
  void Subscribe(detail::Observer* o) override { /* push unique */ }
  void Unsubscribe(detail::Observer* o) override { /* erase */ }
 private:
  void Notify();
  T value_;
  std::vector<detail::Observer*> observers_;
};

// Partial specialization or helper: for std::vector<U>, Set always Notify (skip ==).
template <typename U>
class Signal<std::vector<U>> : public detail::ISignal {
 public:
  explicit Signal(std::vector<U> init = {}) : value_(std::move(init)) {}
  const std::vector<U>& Peek() const { return value_; }
  const std::vector<U>& Get() const {
    if (auto* o = detail::CurrentObserver()) {
      o->Track(const_cast<Signal*>(this));
    }
    return value_;
  }
  void Set(std::vector<U> next) {
    value_ = std::move(next);
    Notify();
  }
  void Subscribe(detail::Observer* o) override;
  void Unsubscribe(detail::Observer* o) override;
 private:
  void Notify();
  std::vector<U> value_;
  std::vector<detail::Observer*> observers_;
};

template <typename T>
class Computed {
 public:
  explicit Computed(std::function<T()> fn) : fn_(std::move(fn)) {}
  T Get() const {
    // Run fn_ under a temporary Observer that rebinds deps; cache dirty flag.
    // Minimal v1: recompute every Get() while tracking fn_ deps into caller.
    if (auto* o = detail::CurrentObserver()) {
      // Ensure upstream signals track the caller's observer:
      // push CurrentObserver, call fn_, pop.
    }
    detail::Observer* prev = detail::CurrentObserver();
    // For v1 simplicity: just call fn_() with CurrentObserver unchanged so
    // nested Get() on Signals register the active Observe effect.
    return fn_();
  }
 private:
  std::function<T()> fn_;
};

}  // namespace auralite::reactive
```

Implement `Observe` as an `Observer` that runs `effect` immediately and on `OnDepsDirty` (batched).

- [ ] **Step 2: Implement `observe.cpp` + wire CMake `reactive_test`**

Add sources to a new static chunk **inside** `auralite_ui` later; for Task 1, either:
- temporary object lib `auralite_reactive`, or
- add files to `auralite_ui` now (preferred — one link target).

`examples/reactive_test/main.cpp` (console):

```cpp
#include "auralite/reactive/signal.h"
#include "auralite/reactive/observe.h"
#include <cstdio>
#include <string>

int main() {
  using namespace auralite::reactive;
  int hits = 0;
  Signal<int> n{0};
  auto sub = Observe([&] {
    (void)n.Get();
    ++hits;
  });
  // Observe runs once at subscribe
  if (hits != 1) return 1;
  n.Set(1);
  if (hits != 2) return 2;
  n.Set(1);  // equal skip
  if (hits != 2) return 3;
  {
    Signal<int> a{1}, b{2};
    Computed<int> sum{[&] { return a.Get() + b.Get(); }};
    int seen = -1;
    auto s2 = Observe([&] { seen = sum.Get(); });
    if (seen != 3) return 4;
    a.Set(5);
    if (seen != 7) return 5;
  }
  sub = {};  // unsubscribe
  n.Set(9);
  if (hits != 2) return 6;
  std::puts("reactive_test ok");
  return 0;
}
```

CMake:

```cmake
# inside auralite_ui sources:
#   auralite/reactive/observe.cpp
# and headers under auralite/reactive/

add_executable(reactive_test examples/reactive_test/main.cpp)
target_link_libraries(reactive_test PRIVATE AuraLite::UINext)
# console subsystem
```

- [ ] **Step 3: Build and run `reactive_test`**

```bat
cmake --build build --config Debug --target reactive_test
bin\x64\Debug\reactive_test.exe
```

Expected: `reactive_test ok` exit 0

- [ ] **Step 4: Commit** (only if user asked)

```bash
git add auralite/reactive examples/reactive_test CMakeLists.txt
git commit -m "feat(reactive): add Signal, Computed, and Observe"
```

---

### Task 2: `Application` → `MessageLoopForUI` + link Base

**Files:**
- Modify: `auralite/ui/application.cpp`
- Modify: `auralite/ui/application.h` (comment: requires live MessageLoop)
- Modify: `CMakeLists.txt` — `target_link_libraries(auralite_ui PUBLIC AuraLite::Base)` when `AURALITE_BUILD_LEGACY`

**Interfaces:**
- Consumes: `MessageLoop` / `MessageLoopForUI` from `message_framework/message_loop.h`
- Produces: `Application::Run()` pumps UI via MessageLoop (demos unchanged at call site)

- [ ] **Step 1: Link Base into `auralite_ui`**

```cmake
if(AURALITE_BUILD_LEGACY)
  target_link_libraries(auralite_ui PUBLIC AuraLite::Base)
else()
  message(FATAL_ERROR "Phase 3 auralite_ui requires AURALITE_BUILD_LEGACY for MessageLoop")
endif()
```

Resolve WINVER: keep `auralite_ui` at `0x0A00`; Base stays `0x0601` — acceptable for MessageLoop.

- [ ] **Step 2: Rewrite `Application::Run`**

```cpp
#include "auralite/ui/application.h"
#include "message_framework/message_loop.h"
#include <windows.h>

namespace auralite::ui {

void Application::EnableDpiAwareness() { /* unchanged */ }

int Application::Run() {
  MessageLoopForUI loop;
  // Default: process all Windows messages (null dispatcher uses pump default).
  loop.Run(nullptr);
  return 0;
}

}  // namespace auralite::ui
```

If `Run(nullptr)` is invalid, use empty `Dispatcher` that returns `true` from `Dispatch` after `TranslateMessage`/`DispatchMessage` — match `FamilyShell` / AuraLite samples.

Check `MessageLoopForUI::Run` signature in `message_loop.h` and mirror Shell’s `MessageLoopForUI::current()->Run(&handler)` pattern **inside** `Application::Run` by constructing the loop on the stack first so `current()` is set.

- [ ] **Step 3: Smoke existing demos**

```bat
cmake --build build --config Debug --target ui_gallery theme_test login_demo
bin\x64\Debug\theme_test.exe
```

Expected: `theme_test` still passes; `ui_gallery` / `login_demo` open and quit cleanly.

- [ ] **Step 4: Commit** (if asked)

```bash
git commit -m "feat(ui): run Application on MessageLoopForUI"
```

---

### Task 3: `auralite::async` Awaiters

**Files:**
- Create: `auralite/async/task_lambda.h`
- Create: `auralite/async/awaiters.h`
- Create: `auralite/async/awaiters.cpp`
- Modify: `CMakeLists.txt`
- Extend: `examples/reactive_test/main.cpp` **or** add `examples/async_test/main.cpp` (prefer extend reactive_test with a `#ifdef` section / second exe `async_test`)

**Interfaces:**
- Produces:
  - `auralite::async::PostFn(std::function<void()>)` helper posting `LambdaTask`
  - `co_await ResumeOnUi()`
  - `co_await Delay(int ms)`
  - `co_await RunAsync(std::function<void()>)` — worker `std::thread`, then `ResumeOnUi`
  - `SpawnUi(std::coroutine_handle<> / task type)` fire-and-forget on UI thread

- [ ] **Step 1: Lambda Task**

```cpp
// auralite/async/task_lambda.h
#pragma once
#include "message_framework/task.h"
#include <functional>
#include <utility>

namespace auralite::async {

class LambdaTask : public Task {
 public:
  explicit LambdaTask(std::function<void()> fn) : fn_(std::move(fn)) {}
  void Run() override {
    if (fn_) fn_();
  }
 private:
  std::function<void()> fn_;
};

inline void PostTo(MessageLoop* loop, std::function<void()> fn) {
  loop->PostTask(new LambdaTask(std::move(fn)));
}

}  // namespace auralite::async
```

- [ ] **Step 2: Awaiters (MSVC C++20)**

```cpp
// awaiters.h — sketch
struct ResumeOnUiAwaiter {
  bool await_ready() const noexcept {
    return MessageLoop::current() &&
           MessageLoop::current()->thread_id() == /* current */ GetCurrentThreadId();
        // If MessageLoop has no thread_id API, use BelongsToCurrentThread via proxy:
        // always return false to always post (simpler, correct).
  }
  void await_suspend(std::coroutine_handle<> h) const {
    auto* loop = MessageLoop::current();
    PostTo(loop, [h]() mutable { h.resume(); });
  }
  void await_resume() const noexcept {}
};

inline ResumeOnUiAwaiter ResumeOnUi() { return {}; }

struct DelayAwaiter {
  int ms;
  bool await_ready() const noexcept { return ms <= 0; }
  void await_suspend(std::coroutine_handle<> h) const {
    MessageLoop::current()->PostDelayedTask(new LambdaTask([h]() mutable { h.resume(); }), ms);
  }
  void await_resume() const noexcept {}
};

// RunAsync: start std::thread running fn; join path posts resume to UI loop proxy
// captured at await_suspend time via MessageLoopProxy::CreateForCurrentThread().
```

`SpawnUi`: define a minimal `FireAndForget` task type with `promise_type` that `initial_suspend` never suspends / `final_suspend` destroys; unhandled exceptions log to `OutputDebugString` / `fprintf` (no `terminate` in demo path).

- [ ] **Step 3: `async_test` console**

```cpp
#include "auralite/async/awaiters.h"
#include "message_framework/message_loop.h"
// Start MessageLoopForUI on main; SpawnUi coroutine:
//   co_await Delay(10);
//   co_await RunAsync([]{ /* sleep 20ms */ });
//   flag = true; MessageLoop::current()->Quit();
// loop.Run(nullptr); assert flag
```

- [ ] **Step 4: Build/run**

```bat
cmake --build build --config Debug --target async_test
bin\x64\Debug\async_test.exe
```

Expected: exit 0

- [ ] **Step 5: Commit** (if asked)

---

### Task 4: Node `visible` + Button `enabled` + `OwnSubscription`

**Files:**
- Modify: `auralite/ui/node.h`, `node.cpp`
- Modify: `auralite/ui/button.h`, `button.cpp`
- Modify: `auralite/ui/window.cpp` (hit-test / paint skip if needed at root walk)

**Interfaces:**
- Produces:
  - `Node& set_visible(bool)`; `bool visible() const`
  - `void OwnSubscription(auralite::reactive::Subscription)`
  - `Button& set_enabled(bool)`; `bool enabled() const`
- Paint/HitTest: invisible nodes skipped; disabled Button ignores click/key activate

- [ ] **Step 1: Node fields**

```cpp
// node.h
#include "auralite/reactive/observe.h"
bool visible() const { return visible_; }
Node& set_visible(bool v);
void OwnSubscription(reactive::Subscription sub);
// private:
bool visible_ = true;
std::vector<reactive::Subscription> owned_subs_;
```

In `Paint` default and `HitTest`: if `!visible_` return / skip self and children as appropriate (invisible = not hittable, not painted).

- [ ] **Step 2: Button enabled**

```cpp
Button& set_enabled(bool e);
bool enabled() const { return enabled_; }
```

`OnMouseUp` / `OnKey`: if `!enabled_` return; `Paint`: use muted theme colors when disabled.

- [ ] **Step 3: Build `ui_gallery`** — visual smoke

- [ ] **Step 4: Commit** (if asked)

---

### Task 5: Bind helpers — Text / Visible / Enabled

**Files:**
- Create: `auralite/ui/bind.h`
- Create: `auralite/ui/bind.cpp` (if non-header)
- Modify: `auralite/ui/window.h/.cpp` — `RequestInvalidate()` coalescing per turn (optional helper used by binds)

**Interfaces:**
- Consumes: `Signal`/`Computed`, `Observe`, Label/Button `text()`, Node `set_visible`, Button `set_enabled`
- Produces:
  - `Subscription BindText(Label&, /* readable wstring */)`
  - same for `Button&`
  - `Subscription BindVisible(Node&, /* bool readable */)`
  - `Subscription BindEnabled(Button&, /* bool readable */)`
- Readable = anything with `Get()` returning the value (Signal or Computed)

Template sketch:

```cpp
template <typename TextSrc>
reactive::Subscription BindText(Label& label, TextSrc& src) {
  return reactive::Observe([&label, &src] {
    label.text(src.Get());
    if (auto* w = FindWindowFor(&label)) w->Invalidate();
  });
}
```

Provide `FindWindowFor(Node*)` walking parent chain — if missing, add `Node::window()` weak set by `Window::SetRoot`.

**Preferred:** `Window::SetRoot` sets a back-pointer on the tree (`Node::set_host_window(Window*)`) so binds call `host->Invalidate()`.

- [ ] **Step 1: Host window pointer on Node**

```cpp
Window* host_window() const;
void set_host_window(Window* w);  // SetRoot + AddChild propagate
```

- [ ] **Step 2: Implement Bind***  

- [ ] **Step 3: Unit-style check in `reactive_demo` scaffolding or small console with mock** — full UI in Task 7

- [ ] **Step 4: Commit** (if asked)

---

### Task 6: `BindItems` → `VirtualList` (whole vector)

**Files:**
- Modify: `auralite/ui/bind.h`
- Modify: `auralite/ui/virtual_list.h` if needed (no API change preferred)

**Interfaces:**
- Produces: `BindItems(VirtualList& list, Signal<std::vector<std::wstring>>& items)`
  - On change: keep pointer/ref to vector via `Peek`/`Get`; set `item_count`, `item_text`, call `InvalidateData()`
- Does **not** implement ItemList bind in this phase (spec: one of the two)

```cpp
inline reactive::Subscription BindItems(
    VirtualList& list,
    reactive::Signal<std::vector<std::wstring>>& items) {
  list.item_kind([](int) { return VirtualListItemKind::Text; });
  return reactive::Observe([&list, &items] {
    const auto& v = items.Get();
    list.item_count([&items] {
      return static_cast<int>(items.Peek().size());
    });
    list.item_text([&items](int i) {
      const auto& v = items.Peek();
      if (i < 0 || i >= static_cast<int>(v.size())) return std::wstring{};
      return v[static_cast<size_t>(i)];
    });
    list.InvalidateData();
    if (auto* w = list.host_window()) w->Invalidate();
  });
}
```

Note: re-assigning `item_count`/`item_text` every Observe is fine; ensure lambdas capture `items` by ref safely for window lifetime.

- [ ] **Step 1: Implement + compile**
- [ ] **Step 2: Commit** (if asked)

---

### Task 7: `reactive_demo` (events + coroutine list load)

**Files:**
- Create: `examples/reactive_demo/main.cpp`
- Modify: `CMakeLists.txt` (`WIN32` exe, link `AuraLite::UINext`)

**Interfaces:**
- Consumes: all prior tasks
- Produces: runnable acceptance demo

Demo behavior:
1. `Signal<int> count` + `Computed<wstring>` label text; Button `on_click` → `count.Set(count.Peek()+1)`; `BindText(label, computed)`; `OwnSubscription` on root
2. Button “Load” → `SpawnUi` coroutine: `co_await RunAsync([]{ /* build vector */ });` then `items.Set(vec);`
3. `BindItems(list, items)`

```cpp
Application::EnableDpiAwareness();
Window window;
window.Create(L"reactive_demo", 480, 640);
// build Column with Label, Buttons, VirtualList
// OwnSubscription on column/root
window.SetRoot(std::move(root));
return Application::Run();
```

- [ ] **Step 1: Write demo**
- [ ] **Step 2: Build and manually verify**

```bat
cmake --build build --config Debug --target reactive_demo
bin\x64\Debug\reactive_demo.exe
```

Expected: click increments label; Load fills list after short delay without crash on close mid-load (generation: capture `std::shared_ptr<std::atomic<bool>> alive` from Window — add `Window::alive_flag()` in this task if not done in Task 3).

**Window cancel:** In Task 7, add:

```cpp
// window.h
std::shared_ptr<std::atomic_bool> alive_flag() const { return alive_; }
// ctor: alive_ = std::make_shared<std::atomic_bool>(true);
// dtor: *alive_ = false;
```

Coroutines check `alive` before `items.Set`.

- [ ] **Step 3: Commit** (if asked)

---

### Task 8: README + regression pass

**Files:**
- Modify: `README.md` (AuraLite) — Phase 3 section
- Optionally touch: `family_win_desktop/docs/superpowers/specs/2026-08-15-auralite-phase3-reactive-async-design.md` status → Implemented (when done)

**README bullets:**
- Namespaces `reactive` / `async` / `Bind*`
- Thread rule: Signal on UI thread only
- One-way + events example (5–10 lines)
- Awaiters: `ResumeOnUi`, `Delay`, `RunAsync`, `SpawnUi`
- Non-goals: YAML bind, two-way, ObservableList diff
- Demos: `reactive_test`, `async_test`, `reactive_demo`

- [ ] **Step 1: Update README**
- [ ] **Step 2: Rebuild gallery / theme_test / login_demo / reactive_***  

```bat
cmake --build build --config Debug --target theme_test reactive_test async_test reactive_demo ui_gallery login_demo
```

- [ ] **Step 3: Mark spec status Implemented** (same PR/commit when finishing)
- [ ] **Step 4: Commit** (if asked)

```bash
git commit -m "docs: document AuraLite phase 3 reactive/async"
```

---

## Spec coverage checklist

| Spec requirement | Task |
|------------------|------|
| Application MessageLoopForUI | 2 |
| co_await UI / delay / worker→UI | 3 |
| Signal / Computed / unsubscribe | 1 |
| Bind text / visible / enabled | 4–5 |
| BindItems whole vector | 6 |
| reactive_demo events + async list | 7 |
| README | 8 |
| No YAML / two-way / list diff | Constraints |
| Destroyed window no resume UAF | 7 (`alive_flag`) |

## Placeholder / consistency self-review

- APIs named consistently: `Get`/`Set`/`Peek`, `Observe`, `ResumeOnUi`, `Delay`, `RunAsync`, `SpawnUi`, `BindText`/`BindVisible`/`BindEnabled`/`BindItems`
- `VirtualList` chosen for `BindItems` (not ItemList)
- No TBD left in tasks
