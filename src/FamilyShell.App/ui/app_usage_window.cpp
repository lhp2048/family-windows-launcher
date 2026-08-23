#include "ui/app_usage_window.h"

#include <algorithm>
#include <cwctype>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "family_shell/usage_control.h"
#include "mx/ui.h"
#include "ui/app_toast.h"
#include "ui/shell_popup_menu.h"

namespace family_shell {
namespace ui {
namespace {

constexpr int kWinW = 1180;
constexpr int kWinH = 820;
constexpr int kMinW = 880;
constexpr int kMinH = 560;

AppUsageWindowCallbacks g_cb = {};

struct AppUsageSession {
  std::unique_ptr<mx::ui::Window> window;
  UsageControlConfig usage;
  std::vector<ShortcutEntry> apps;
  std::vector<std::string> fav_ids;
  std::vector<std::string> system_ids;
  std::vector<std::string> custom_ids;
};

std::unique_ptr<AppUsageSession> g_session;

mx::ui::Window* UsageHost() {
  return (g_session && g_session->window) ? g_session->window.get() : nullptr;
}

std::string NewPolicyId() {
  SYSTEMTIME st = {};
  GetLocalTime(&st);
  char buf[64];
  sprintf_s(buf, "p-%04u%02u%02u%02u%02u%02u", st.wYear, st.wMonth, st.wDay, st.wHour,
            st.wMinute, st.wSecond);
  return std::string(buf);
}

std::wstring FormatWindowsSummary(const std::vector<UsageTimeWindow>& wins) {
  if (wins.empty()) {
    return L"全天";
  }
  std::wstring s;
  for (size_t i = 0; i < wins.size(); ++i) {
    if (i) {
      s += L",";
    }
    wchar_t buf[32];
    swprintf_s(buf, L"%02d:%02d-%02d:%02d", wins[i].startMinutes / 60,
               wins[i].startMinutes % 60, wins[i].endMinutes / 60,
               wins[i].endMinutes % 60);
    s += buf;
  }
  return s;
}

std::wstring FormatHhMm(int minutes) {
  if (minutes < 0) {
    minutes = 0;
  }
  if (minutes > 24 * 60) {
    minutes = 24 * 60;
  }
  wchar_t buf[16];
  swprintf_s(buf, L"%02d:%02d", minutes / 60, minutes % 60);
  return std::wstring(buf);
}

bool ParseHhMm(const std::wstring& text, int* out_minutes) {
  if (!out_minutes) {
    return false;
  }
  int h = 0;
  int m = 0;
  if (swscanf_s(text.c_str(), L"%d:%d", &h, &m) != 2) {
    return false;
  }
  if (h < 0 || h > 24 || m < 0 || m > 59) {
    return false;
  }
  *out_minutes = h * 60 + m;
  if (*out_minutes > 24 * 60) {
    *out_minutes = 24 * 60;
  }
  return true;
}

void SplitMinutes(int minutes, int* hour, int* minute) {
  if (minutes < 0) {
    minutes = 0;
  }
  if (minutes > 24 * 60) {
    minutes = 24 * 60;
  }
  *hour = minutes / 60;
  *minute = minutes % 60;
}

int JoinMinutes(int hour, int minute, bool allow_24) {
  if (allow_24 && hour >= 24) {
    return 24 * 60;
  }
  if (hour < 0) {
    hour = 0;
  }
  if (hour > 23) {
    hour = 23;
  }
  if (minute < 0) {
    minute = 0;
  }
  if (minute > 59) {
    minute = 59;
  }
  return hour * 60 + minute;
}

// HH:MM steppers (MxUI SpinBox): type digits or use chevrons / wheel / arrows.
mx::ui::Row* MakeTimeOfDayEditor(int minutes, bool allow_end_24,
                                 std::function<void(int mins)> on_commit) {
  int hour = 0;
  int minute = 0;
  SplitMinutes(minutes, &hour, &minute);

  auto* row = new mx::ui::Row();
  row->spacing(4.f).hug_width().fixed_height(36.f).v_align(mx::ui::Align::Center);

  auto* hour_spin = new mx::ui::SpinBox();
  hour_spin->value(hour)
      .min_value(0)
      .max_value(allow_end_24 ? 24 : 23)
      .step(1)
      .decimals(0)
      .wrap(true)
      .font_size(12.f)
      .fixed_width(64.f)
      .fixed_height(36.f);

  auto* colon = new mx::ui::Label();
  colon->text(L":")
      .align(mx::ui::TextAlign::Center)
      .font_size(14.f)
      .fixed_width(10.f)
      .fixed_height(36.f);

  auto* min_spin = new mx::ui::SpinBox();
  min_spin->value(minute)
      .min_value(0)
      .max_value(59)
      .step(5)
      .decimals(0)
      .wrap(true)
      .font_size(12.f)
      .fixed_width(64.f)
      .fixed_height(36.f);

  auto apply = [hour_spin, min_spin, allow_end_24, on_commit] {
    int h = static_cast<int>(hour_spin->value());
    int m = static_cast<int>(min_spin->value());
    if (allow_end_24 && h >= 24) {
      h = 24;
      m = 0;
      if (static_cast<int>(min_spin->value()) != 0) {
        min_spin->value(0);
      }
    }
    if (on_commit) {
      on_commit(JoinMinutes(h, m, allow_end_24));
    }
  };

  hour_spin->on_changed([apply](double) { apply(); });
  min_spin->on_changed([apply](double) { apply(); });

  row->AddChild(std::unique_ptr<mx::ui::SpinBox>(hour_spin));
  row->AddChild(std::unique_ptr<mx::ui::Label>(colon));
  row->AddChild(std::unique_ptr<mx::ui::SpinBox>(min_spin));
  return row;
}

std::wstring FormatWindowsShort(const std::vector<UsageTimeWindow>& wins) {
  if (wins.empty()) {
    return L"全天";
  }
  if (wins.size() == 1) {
    return FormatHhMm(wins[0].startMinutes) + L"–" + FormatHhMm(wins[0].endMinutes);
  }
  return std::to_wstring(wins.size()) + L" 段";
}

std::wstring MeterShort(const std::string& mode) {
  if (mode == "process") {
    return L"进程";
  }
  if (mode == "foreground") {
    return L"前台";
  }
  return L"默认";
}

int MeterIndex(const std::string& mode) {
  if (mode == "process") {
    return 2;
  }
  if (mode == "foreground") {
    return 1;
  }
  return 0;
}

std::string MeterFromIndex(int idx) {
  if (idx == 2) {
    return "process";
  }
  if (idx == 1) {
    return "foreground";
  }
  return "default";
}

mx::ui::Button* MakeBtn(const wchar_t* label, float w, std::function<void()> fn,
                        mx::ui::ButtonVariant v = mx::ui::ButtonVariant::Secondary) {
  auto* b = new mx::ui::Button();
  b->text(label).preferred_size(w, 32.f).variant(v).on_click(std::move(fn));
  return b;
}

POINT ScreenPointBelowNode(mx::ui::Window* window, mx::ui::Node* node) {
  POINT pt = {0, 0};
  if (!window || !node || !window->hwnd()) {
    return pt;
  }
  const mx::RectF b = node->bounds();
  const float dpi = window->dpi();
  pt.x = static_cast<LONG>(mx::PxFromDip(b.x, dpi));
  pt.y = static_cast<LONG>(mx::PxFromDip(b.y + b.h + 2.f, dpi));
  ClientToScreen(window->hwnd(), &pt);
  return pt;
}

std::wstring ToLowerCopy(std::wstring s) {
  for (size_t i = 0; i < s.size(); ++i) {
    s[i] = static_cast<wchar_t>(towlower(s[i]));
  }
  return s;
}

bool PathInCatalog(const UsageControlConfig& usage, const std::wstring& path) {
  for (size_t i = 0; i < usage.catalog.size(); ++i) {
    if (_wcsicmp(usage.catalog[i].path.c_str(), path.c_str()) == 0) {
      return true;
    }
  }
  return false;
}

int UsedMinutesToday(const UsageControlConfig& usage, const std::string& app_id) {
  const std::string day = LocalDayString();
  for (size_t i = 0; i < usage.dayStats.size(); ++i) {
    if (usage.dayStats[i].appId == app_id && usage.dayStats[i].day == day) {
      return usage.dayStats[i].usedMinutes;
    }
  }
  return 0;
}

std::set<std::string> IdSetFrom(const std::vector<std::string>* ids) {
  std::set<std::string> out;
  if (!ids) {
    return out;
  }
  for (size_t i = 0; i < ids->size(); ++i) {
    if (!(*ids)[i].empty()) {
      out.insert((*ids)[i]);
    }
  }
  return out;
}

bool PassesSourceFilter(int source_idx, const std::string& app_id,
                        const std::set<std::string>& fav,
                        const std::set<std::string>& system,
                        const std::set<std::string>& custom) {
  if (source_idx <= 0) {
    return true;
  }
  if (source_idx == 1) {
    return fav.find(app_id) != fav.end();
  }
  if (source_idx == 2) {
    return system.find(app_id) != system.end();
  }
  if (source_idx == 3) {
    return custom.find(app_id) != custom.end();
  }
  return true;
}

std::vector<std::string> CollectVisibleAppIds(
    const UsageControlConfig& usage, const std::vector<ShortcutEntry>& apps,
    const std::wstring& q, int status_idx, int source_idx,
    const std::set<std::string>& fav, const std::set<std::string>& system,
    const std::set<std::string>& custom) {
  std::vector<std::string> ids;
  for (size_t i = 0; i < apps.size(); ++i) {
    const std::string app_id = NormalizeUsageAppId(apps[i].path);
    if (app_id.empty()) {
      continue;
    }
    if (!PassesSourceFilter(source_idx, app_id, fav, system, custom)) {
      continue;
    }
    const bool controlled = FindUsageBinding(usage, app_id) != nullptr;
    if (!q.empty()) {
      const std::wstring title = ToLowerCopy(apps[i].title);
      const std::wstring path = ToLowerCopy(apps[i].path);
      if (title.find(q) == std::wstring::npos && path.find(q) == std::wstring::npos) {
        continue;
      }
    }
    if (status_idx == 1 && !controlled) {
      continue;
    }
    if (status_idx == 2 && controlled) {
      continue;
    }
    ids.push_back(app_id);
  }
  return ids;
}

struct AppUsageRowData {
  ShortcutEntry sc;
  std::string app_id;
  bool controlled = false;
  bool manual = false;
};

template <typename T>
T* FindNode(mx::ui::Node& root, const char* name) {
  return dynamic_cast<T*>(root.FindByName(name));
}

std::unique_ptr<mx::ui::Node> MakeAppListRowTemplate() {
  auto* card = new mx::ui::Column();
  card->set_name("card");
  card->padding(6.f).spacing(0.f).fill_width().fill_height();

  auto* row = new mx::ui::Row();
  row->spacing(10.f).fill_width().fill_height().v_align(mx::ui::Align::Center);

  auto* sel = new mx::ui::Checkbox();
  sel->set_name("sel");
  sel->fixed_width(22.f).fixed_height(22.f);
  row->AddChild(std::unique_ptr<mx::ui::Checkbox>(sel));

  auto* icon = new mx::ui::Label();
  icon->set_name("icon");
  icon->text(L"").fixed_width(36.f).fixed_height(36.f);
  icon->bg(mx::ui::Theme::Active().surface_alt);
  row->AddChild(std::unique_ptr<mx::ui::Label>(icon));

  auto* mid = new mx::ui::Column();
  mid->spacing(2.f).fill_width().hug_height().weight(1.f);

  auto* title_row = new mx::ui::Row();
  title_row->spacing(8.f).fill_width().fixed_height(20.f).v_align(mx::ui::Align::Center);
  auto* title = new mx::ui::Label();
  title->set_name("title");
  title->font_size(13.f).fill_width().fixed_height(20.f);
  title_row->AddChild(std::unique_ptr<mx::ui::Label>(title));
  auto* manual = new mx::ui::Label();
  manual->set_name("manual");
  manual->text(L"手动")
      .font_size(11.f)
      .color(mx::ui::Theme::Active().accent)
      .fixed_width(36.f)
      .fixed_height(18.f);
  title_row->AddChild(std::unique_ptr<mx::ui::Label>(manual));
  mid->AddChild(std::unique_ptr<mx::ui::Row>(title_row));

  auto* path = new mx::ui::Label();
  path->set_name("path");
  path->font_size(11.f)
      .color(mx::ui::Theme::Active().text_muted)
      .fill_width()
      .fixed_height(16.f);
  mid->AddChild(std::unique_ptr<mx::ui::Label>(path));

  auto* sum = new mx::ui::Label();
  sum->set_name("sum");
  sum->font_size(11.f)
      .color(mx::ui::Theme::Active().text_muted)
      .fill_width()
      .fixed_height(16.f);
  mid->AddChild(std::unique_ptr<mx::ui::Label>(sum));
  row->AddChild(std::unique_ptr<mx::ui::Column>(mid));

  auto* en = new mx::ui::Switch();
  en->set_name("enable");
  en->fixed_width(44.f).fixed_height(28.f);
  row->AddChild(std::unique_ptr<mx::ui::Switch>(en));

  auto* status = new mx::ui::Label();
  status->set_name("status");
  status->font_size(11.f).fixed_width(48.f).fixed_height(20.f);
  row->AddChild(std::unique_ptr<mx::ui::Label>(status));

  auto* policy_btn = new mx::ui::Button();
  policy_btn->set_name("policy");
  policy_btn->text(L"换策略").preferred_size(64.f, 32.f);
  row->AddChild(std::unique_ptr<mx::ui::Button>(policy_btn));

  auto* unbind_btn = new mx::ui::Button();
  unbind_btn->set_name("unbind");
  unbind_btn->text(L"解除").preferred_size(56.f, 32.f);
  row->AddChild(std::unique_ptr<mx::ui::Button>(unbind_btn));

  card->AddChild(std::unique_ptr<mx::ui::Row>(row));
  return std::unique_ptr<mx::ui::Node>(card);
}

struct AppsPageState;
void BindAppListRow(int index, mx::ui::Node& root, const mx::ui::ItemListRowState& state,
                    const std::shared_ptr<AppsPageState>& self);

struct AppsPageState {
  UsageControlConfig* usage = nullptr;
  std::vector<ShortcutEntry>* apps = nullptr;
  std::vector<std::string>* fav_ids = nullptr;
  std::vector<std::string>* system_ids = nullptr;
  std::vector<std::string>* custom_ids = nullptr;
  mx::ui::Window* window = nullptr;
  mx::ui::ItemList* app_list = nullptr;
  mx::ui::TextField* search = nullptr;
  mx::ui::Combo* source_filter = nullptr;
  mx::ui::Combo* filter = nullptr;
  mx::ui::Button* apply_btn = nullptr;
  mx::ui::Button* select_toggle = nullptr;
  mx::ui::Label* count_lab = nullptr;
  mx::ui::Button* man_toggle = nullptr;
  mx::ui::Column* man_card = nullptr;
  std::vector<AppUsageRowData> visible_rows;
  bool binding_rows_ = false;
  std::shared_ptr<std::vector<std::string>> selected =
      std::make_shared<std::vector<std::string>>();

  void DeferUi(std::function<void()> fn) {
    if (window) {
      window->Defer(std::move(fn));
      return;
    }
    fn();
  }

  bool IsSelected(const std::string& id) const {
    return selected &&
           std::find(selected->begin(), selected->end(), id) != selected->end();
  }

  void SetSelected(const std::string& id, bool on) {
    if (!selected) {
      return;
    }
    auto it = std::find(selected->begin(), selected->end(), id);
    if (on && it == selected->end()) {
      selected->push_back(id);
    } else if (!on && it != selected->end()) {
      selected->erase(it);
    }
  }

  void SyncBatchChrome();
  void SyncSelectToggle();
  bool AllVisibleSelected() const;
  void RebuildVisibleRows();
  void RefreshList(const std::shared_ptr<AppsPageState>& self);
  void SelectAllVisible(const std::shared_ptr<AppsPageState>& self);
  void ClearSelection(const std::shared_ptr<AppsPageState>& self);
  void ToggleSelectAllVisible(const std::shared_ptr<AppsPageState>& self);
  void ApplyPolicyToSelected(const std::shared_ptr<AppsPageState>& self,
                             const std::string& policy_id);
  void SetEnabledOnSelected(const std::shared_ptr<AppsPageState>& self, bool on);
  void UnbindSelected(const std::shared_ptr<AppsPageState>& self);
  void ShowBatchApplyMenu(const std::shared_ptr<AppsPageState>& self,
                          mx::ui::Button* anchor);
  void Toast(const wchar_t* msg);
};

void AppsPageState::Toast(const wchar_t* msg) {
  if (!window || !msg) {
    return;
  }
  window->ShowToast(MakeAppToast(msg, AppToastKind::Info, 1.5f));
}

void AppsPageState::SyncBatchChrome() {
  SyncSelectToggle();
}

bool AppsPageState::AllVisibleSelected() const {
  if (!selected || !usage || !apps) {
    return false;
  }
  const std::wstring q =
      search ? ToLowerCopy(search->text()) : std::wstring();
  const int status_idx = filter ? filter->selected() : 0;
  const int source_idx = source_filter ? source_filter->selected() : 0;
  const std::set<std::string> fav = IdSetFrom(fav_ids);
  const std::set<std::string> system = IdSetFrom(system_ids);
  const std::set<std::string> custom = IdSetFrom(custom_ids);
  const std::vector<std::string> ids = CollectVisibleAppIds(
      *usage, *apps, q, status_idx, source_idx, fav, system, custom);
  if (ids.empty()) {
    return false;
  }
  for (size_t i = 0; i < ids.size(); ++i) {
    if (!IsSelected(ids[i])) {
      return false;
    }
  }
  return true;
}

void AppsPageState::SyncSelectToggle() {
  if (!select_toggle) {
    return;
  }
  const unsigned n =
      selected ? static_cast<unsigned>(selected->size()) : 0u;
  wchar_t buf[64];
  if (AllVisibleSelected()) {
    swprintf_s(buf, L"去全选（%u）", n);
  } else {
    swprintf_s(buf, L"全选（%u）", n);
  }
  select_toggle->text(buf);
  select_toggle->Invalidate();
}

void AppsPageState::ToggleSelectAllVisible(const std::shared_ptr<AppsPageState>& self) {
  if (AllVisibleSelected()) {
    ClearSelection(self);
  } else {
    SelectAllVisible(self);
  }
}

void AppsPageState::ClearSelection(const std::shared_ptr<AppsPageState>& self) {
  if (selected) {
    selected->clear();
  }
  SyncBatchChrome();
  RefreshList(self);
}

void AppsPageState::SelectAllVisible(const std::shared_ptr<AppsPageState>& self) {
  if (!selected || !usage || !apps) {
    return;
  }
  const std::wstring q =
      search ? ToLowerCopy(search->text()) : std::wstring();
  const int status_idx = filter ? filter->selected() : 0;
  const int source_idx = source_filter ? source_filter->selected() : 0;
  const std::set<std::string> fav = IdSetFrom(fav_ids);
  const std::set<std::string> system = IdSetFrom(system_ids);
  const std::set<std::string> custom = IdSetFrom(custom_ids);
  const std::vector<std::string> ids = CollectVisibleAppIds(
      *usage, *apps, q, status_idx, source_idx, fav, system, custom);
  for (size_t i = 0; i < ids.size(); ++i) {
    SetSelected(ids[i], true);
  }
  SyncBatchChrome();
  RefreshList(self);
}

void AppsPageState::ApplyPolicyToSelected(
    const std::shared_ptr<AppsPageState>& self, const std::string& policy_id) {
  if (!usage || !selected || selected->empty() || policy_id.empty()) {
    return;
  }
  if (!FindUsagePolicy(*usage, policy_id)) {
    return;
  }
  for (size_t i = 0; i < selected->size(); ++i) {
    const std::string& aid = (*selected)[i];
    if (UsageBinding* b = FindUsageBindingMutable(usage, aid)) {
      b->policyId = policy_id;
      b->enabled = true;
    } else {
      UsageBinding nb;
      nb.appId = aid;
      nb.policyId = policy_id;
      nb.enabled = true;
      usage->bindings.push_back(nb);
    }
  }
  selected->clear();
  SyncBatchChrome();
  RefreshList(self);
  Toast(L"已批量套用策略");
}

void AppsPageState::SetEnabledOnSelected(
    const std::shared_ptr<AppsPageState>& self, bool on) {
  if (!usage || !selected || selected->empty()) {
    return;
  }
  for (size_t i = 0; i < selected->size(); ++i) {
    if (UsageBinding* b = FindUsageBindingMutable(usage, (*selected)[i])) {
      b->enabled = on;
    }
  }
  selected->clear();
  SyncBatchChrome();
  RefreshList(self);
  Toast(on ? L"已批量启用" : L"已批量关闭");
}

void AppsPageState::UnbindSelected(const std::shared_ptr<AppsPageState>& self) {
  if (!usage || !selected || selected->empty()) {
    return;
  }
  for (size_t i = 0; i < selected->size(); ++i) {
    const std::string& aid = (*selected)[i];
    auto& binds = usage->bindings;
    binds.erase(std::remove_if(binds.begin(), binds.end(),
                               [&](const UsageBinding& b) { return b.appId == aid; }),
                binds.end());
  }
  selected->clear();
  SyncBatchChrome();
  RefreshList(self);
  Toast(L"已批量解除管控");
}

void AppsPageState::ShowBatchApplyMenu(
    const std::shared_ptr<AppsPageState>& self, mx::ui::Button* anchor) {
  if (!window || !window->hwnd() || !anchor) {
    return;
  }
  if (!selected || selected->empty()) {
    Toast(L"请先勾选应用");
    return;
  }
  std::vector<ShellPopupItem> items;
  if (!usage || usage->policies.empty()) {
    items.push_back({L"（请先新建策略）", [] {}});
  } else {
    for (size_t i = 0; i < usage->policies.size(); ++i) {
      const std::string pid = usage->policies[i].id;
      items.push_back({usage->policies[i].name, [self, pid] {
                         self->DeferUi([self, pid] {
                           self->ApplyPolicyToSelected(self, pid);
                         });
                       }});
    }
  }
  ShowShellPopupMenu(window->hwnd(), ScreenPointBelowNode(window, anchor),
                     std::move(items));
}

void AppsPageState::RebuildVisibleRows() {
  visible_rows.clear();
  if (!usage || !apps) {
    return;
  }
  const std::wstring q =
      search ? ToLowerCopy(search->text()) : std::wstring();
  const int status_idx = filter ? filter->selected() : 0;
  const int source_idx = source_filter ? source_filter->selected() : 0;
  const std::set<std::string> fav = IdSetFrom(fav_ids);
  const std::set<std::string> system = IdSetFrom(system_ids);
  const std::set<std::string> custom = IdSetFrom(custom_ids);

  for (size_t i = 0; i < apps->size(); ++i) {
    const std::string app_id = NormalizeUsageAppId((*apps)[i].path);
    if (app_id.empty()) {
      continue;
    }
    if (!PassesSourceFilter(source_idx, app_id, fav, system, custom)) {
      continue;
    }
    AppUsageRowData r;
    r.sc = (*apps)[i];
    r.app_id = app_id;
    r.controlled = FindUsageBinding(*usage, app_id) != nullptr;
    r.manual = PathInCatalog(*usage, r.sc.path);
    if (!q.empty()) {
      const std::wstring title = ToLowerCopy(r.sc.title);
      const std::wstring path = ToLowerCopy(r.sc.path);
      if (title.find(q) == std::wstring::npos && path.find(q) == std::wstring::npos) {
        continue;
      }
    }
    if (status_idx == 1 && !r.controlled) {
      continue;
    }
    if (status_idx == 2 && r.controlled) {
      continue;
    }
    visible_rows.push_back(std::move(r));
  }
  std::stable_sort(visible_rows.begin(), visible_rows.end(),
                   [](const AppUsageRowData& a, const AppUsageRowData& b) {
                     if (a.controlled != b.controlled) {
                       return a.controlled && !b.controlled;
                     }
                     return a.sc.title < b.sc.title;
                   });
}

void BindAppListRow(int index, mx::ui::Node& root, const mx::ui::ItemListRowState& state,
                    const std::shared_ptr<AppsPageState>& self) {
  if (!self || index < 0 ||
      index >= static_cast<int>(self->visible_rows.size()) || !self->usage) {
    return;
  }
  struct BindGuard {
    std::shared_ptr<AppsPageState> st;
    bool prev = false;
    explicit BindGuard(const std::shared_ptr<AppsPageState>& s) : st(s) {
      if (st) {
        prev = st->binding_rows_;
        st->binding_rows_ = true;
      }
    }
    ~BindGuard() {
      if (st) {
        st->binding_rows_ = prev;
      }
    }
  } guard(self);

  const AppUsageRowData& r = self->visible_rows[static_cast<size_t>(index)];
  const std::string app_id = r.app_id;
  UsageBinding* bind = FindUsageBindingMutable(self->usage, app_id);
  const UsagePolicy* pol =
      bind ? FindUsagePolicy(*self->usage, bind->policyId) : nullptr;
  const int used = UsedMinutesToday(*self->usage, app_id);
  const bool blocked =
      bind && bind->enabled && pol &&
      IsUsageBlocked(*self->usage, app_id, LocalMinutesNow(), LocalDayString());
  const bool picked = self->IsSelected(app_id);
  const auto& th = mx::ui::Theme::Active();

  if (mx::ui::Node* card = root.FindByName("card")) {
    if (picked || state.hovered) {
      card->bg(th.accent_soft);
    } else {
      card->bg((index % 2 == 0) ? th.surface : th.surface_alt);
    }
  }

  if (mx::ui::Checkbox* sel = FindNode<mx::ui::Checkbox>(root, "sel")) {
    sel->on_changed({});
    sel->checked(picked);
    sel->on_changed([self, app_id](bool on) {
      if (self->binding_rows_) {
        return;
      }
      self->SetSelected(app_id, on);
      self->SyncBatchChrome();
      self->DeferUi([self] {
        if (self->app_list) {
          self->app_list->InvalidateBinds();
          self->app_list->Invalidate();
        }
      });
    });
  }

  if (mx::ui::Label* title = FindNode<mx::ui::Label>(root, "title")) {
    title->text(r.sc.title);
  }
  if (mx::ui::Label* manual = FindNode<mx::ui::Label>(root, "manual")) {
    manual->set_visible(r.manual);
  }
  if (mx::ui::Label* path = FindNode<mx::ui::Label>(root, "path")) {
    path->text(r.sc.path);
  }
  if (mx::ui::Label* sum = FindNode<mx::ui::Label>(root, "sum")) {
    if (bind && pol) {
      wchar_t line[320];
      swprintf_s(line, L"策略 %s · %d/%d分 · %s · %s%s", pol->name.c_str(), used,
                   pol->dailyLimitMinutes, FormatWindowsShort(pol->windows).c_str(),
                   MeterShort(pol->meterMode).c_str(),
                   bind->enabled ? L"" : L" · 已关闭");
      sum->text(line);
    } else {
      sum->text(L"未管控");
    }
  }

  if (mx::ui::Switch* en = FindNode<mx::ui::Switch>(root, "enable")) {
    if (bind) {
      en->set_visible(true);
      en->on_changed({});
      en->on(bind->enabled);
      en->on_changed([self, app_id](bool on) {
        if (self->binding_rows_) {
          return;
        }
        if (UsageBinding* b = FindUsageBindingMutable(self->usage, app_id)) {
          b->enabled = on;
        }
        self->DeferUi([self] { self->RefreshList(self); });
      });
    } else {
      en->set_visible(false);
    }
  }

  if (mx::ui::Label* status = FindNode<mx::ui::Label>(root, "status")) {
    if (blocked) {
      status->text(L"已锁定").color(th.warning);
    } else if (bind && bind->enabled) {
      status->text(L"启用").color(th.accent);
    } else if (bind) {
      status->text(L"关闭").color(th.text_muted);
    } else {
      status->text(L"—").color(th.text_muted);
    }
  }

  if (mx::ui::Button* policy_btn = FindNode<mx::ui::Button>(root, "policy")) {
    if (bind) {
      policy_btn->set_visible(true);
      policy_btn->on_click([self, app_id] {
        if (!self->window || !self->window->hwnd() || !self->usage) {
          return;
        }
        std::vector<ShellPopupItem> items;
        if (self->usage->policies.empty()) {
          items.push_back({L"（请先新建策略）", [] {}});
        } else {
          for (size_t pi = 0; pi < self->usage->policies.size(); ++pi) {
            const std::string pid = self->usage->policies[pi].id;
            items.push_back({self->usage->policies[pi].name, [self, app_id, pid] {
                               if (UsageBinding* b =
                                       FindUsageBindingMutable(self->usage, app_id)) {
                                 b->policyId = pid;
                               }
                               self->DeferUi([self] { self->RefreshList(self); });
                             }});
          }
        }
        POINT pt = {};
        GetCursorPos(&pt);
        ShowShellPopupMenu(self->window->hwnd(), pt, std::move(items));
      });
    } else {
      policy_btn->set_visible(false);
    }
  }

  if (mx::ui::Button* unbind_btn = FindNode<mx::ui::Button>(root, "unbind")) {
    if (bind) {
      unbind_btn->set_visible(true);
      unbind_btn->on_click([self, app_id] {
        if (!self->usage) {
          return;
        }
        self->usage->bindings.erase(
            std::remove_if(self->usage->bindings.begin(), self->usage->bindings.end(),
                           [&app_id](const UsageBinding& b) {
                             return b.appId == app_id;
                           }),
            self->usage->bindings.end());
        self->SetSelected(app_id, false);
        self->SyncBatchChrome();
        self->DeferUi([self] { self->RefreshList(self); });
      });
    } else {
      unbind_btn->set_visible(false);
    }
  }
}

void AppsPageState::RefreshList(const std::shared_ptr<AppsPageState>& self) {
  if (!self) {
    return;
  }
  self->RebuildVisibleRows();

  if (self->count_lab) {
    self->count_lab->text(std::to_wstring(self->visible_rows.size()));
  }

  if (self->app_list) {
    const int n = static_cast<int>(self->visible_rows.size());
    if (self->app_list->item_count() != n) {
      self->app_list->set_item_count(n);
    } else {
      self->app_list->InvalidateBinds();
    }
    self->app_list->Invalidate();
  }

  self->SyncSelectToggle();
  if (self->window) {
    self->window->RequestLayout();
  }
}

struct PolicyPageState {
  UsageControlConfig* usage = nullptr;
  mx::ui::Window* window = nullptr;
  std::shared_ptr<AppsPageState> apps_page;
  mx::ui::ScrollView* list_sv = nullptr;
  mx::ui::ScrollView* wins_sv = nullptr;
  mx::ui::Column* editor = nullptr;
  mx::ui::Label* empty_lab = nullptr;
  mx::ui::TextField* name = nullptr;
  mx::ui::TextField* limit = nullptr;
  mx::ui::Combo* meter = nullptr;
  std::string selected_id;
  bool loading = false;

  UsagePolicy* Selected();
  void SyncAppsPick();
  void SyncEditorVisibility();
  void RefreshList(const std::shared_ptr<PolicyPageState>& self);
  void RefreshWindows(const std::shared_ptr<PolicyPageState>& self);
  void LoadEditor(const std::shared_ptr<PolicyPageState>& self);
  bool ApplyListSelectionStyle();
  void Select(const std::shared_ptr<PolicyPageState>& self, const std::string& id);
  void CreateNew(const std::shared_ptr<PolicyPageState>& self);
  void DeleteSelected(const std::shared_ptr<PolicyPageState>& self);

  void DeferUi(std::function<void()> fn) {
    if (window) {
      window->Defer(std::move(fn));
      return;
    }
    fn();
  }
};

UsagePolicy* PolicyPageState::Selected() {
  if (!usage || selected_id.empty()) {
    return nullptr;
  }
  for (size_t i = 0; i < usage->policies.size(); ++i) {
    if (usage->policies[i].id == selected_id) {
      return &usage->policies[i];
    }
  }
  return nullptr;
}

void PolicyPageState::SyncAppsPick() {
  if (apps_page) {
    apps_page->RefreshList(apps_page);
  }
}

void PolicyPageState::SyncEditorVisibility() {
  const bool has = Selected() != nullptr;
  if (empty_lab) {
    empty_lab->set_visible(!has);
  }
  if (editor) {
    editor->set_visible(has);
  }
}

void PolicyPageState::RefreshList(const std::shared_ptr<PolicyPageState>& self) {
  if (!list_sv || !usage) {
    return;
  }
  auto col = std::make_unique<mx::ui::Column>();
  col->spacing(6.f).fill_width().hug_height();
  for (size_t i = 0; i < usage->policies.size(); ++i) {
    const UsagePolicy& p = usage->policies[i];
    const bool on = (p.id == selected_id);
    auto* btn = new mx::ui::Button();
    wchar_t line[192];
    swprintf_s(line, L"%s\n%d分 · %s · %s", p.name.c_str(), p.dailyLimitMinutes,
               FormatWindowsShort(p.windows).c_str(), MeterShort(p.meterMode).c_str());
    btn->text(line)
        .font_size(12.f)
        .text_align(mx::TextHAlign::Left)
        .variant(mx::ui::ButtonVariant::Secondary)
        .fill_width()
        .fixed_height(56.f);
    if (on) {
      btn->bg(mx::ui::Theme::Active().accent);
      btn->text_color(mx::ui::Theme::Active().text_on_accent);
    }
    const std::string id = p.id;
    btn->on_click([self, id] {
      self->DeferUi([self, id] { self->Select(self, id); });
    });
    col->AddChild(std::unique_ptr<mx::ui::Button>(btn));
  }
  list_sv->set_content(std::move(col));
  if (window) {
    window->RequestLayout();
  }
}

void PolicyPageState::RefreshWindows(const std::shared_ptr<PolicyPageState>& self) {
  if (!wins_sv) {
    return;
  }
  UsagePolicy* pol = Selected();
  auto col = std::make_unique<mx::ui::Column>();
  col->spacing(6.f).fill_width().hug_height();
  if (!pol || pol->windows.empty()) {
    auto* tip = new mx::ui::Label();
    tip->text(L"全天（未添加时段）")
        .font_size(12.f)
        .color(mx::ui::Theme::Active().text_muted)
        .fill_width()
        .fixed_height(24.f);
    col->AddChild(std::unique_ptr<mx::ui::Label>(tip));
  } else {
    for (size_t i = 0; i < pol->windows.size(); ++i) {
      auto* row = new mx::ui::Row();
      row->spacing(8.f).fill_width().fixed_height(36.f).v_align(mx::ui::Align::Center);
      const size_t idx = i;
      row->AddChild(std::unique_ptr<mx::ui::Row>(MakeTimeOfDayEditor(
          pol->windows[i].startMinutes, false, [self, idx](int mins) {
            if (self->loading) {
              return;
            }
            UsagePolicy* p = self->Selected();
            if (!p || idx >= p->windows.size()) {
              return;
            }
            p->windows[idx].startMinutes = mins;
            self->RefreshList(self);
          })));
      auto* dash = new mx::ui::Label();
      dash->text(L"–")
          .align(mx::ui::TextAlign::Center)
          .font_size(14.f)
          .fixed_width(16.f)
          .fixed_height(36.f);
      row->AddChild(std::unique_ptr<mx::ui::Label>(dash));
      row->AddChild(std::unique_ptr<mx::ui::Row>(MakeTimeOfDayEditor(
          pol->windows[i].endMinutes, true, [self, idx](int mins) {
            if (self->loading) {
              return;
            }
            UsagePolicy* p = self->Selected();
            if (!p || idx >= p->windows.size()) {
              return;
            }
            p->windows[idx].endMinutes = mins;
            self->RefreshList(self);
          })));
      row->AddChild(std::unique_ptr<mx::ui::Button>(MakeBtn(L"删除", 64.f, [self, idx] {
        UsagePolicy* p = self->Selected();
        if (!p || idx >= p->windows.size()) {
          return;
        }
        p->windows.erase(p->windows.begin() + static_cast<std::ptrdiff_t>(idx));
        self->DeferUi([self] {
          self->RefreshWindows(self);
          self->RefreshList(self);
        });
      })));
      col->AddChild(std::unique_ptr<mx::ui::Row>(row));
    }
  }
  wins_sv->set_content(std::move(col));
  if (window) {
    window->RequestLayout();
  }
}

void PolicyPageState::LoadEditor(const std::shared_ptr<PolicyPageState>& self) {
  SyncEditorVisibility();
  UsagePolicy* pol = Selected();
  if (!pol || !name || !limit || !meter) {
    RefreshWindows(self);
    return;
  }
  loading = true;
  name->set_text(pol->name);
  wchar_t lim[32];
  swprintf_s(lim, L"%d", pol->dailyLimitMinutes);
  limit->set_text(lim);
  meter->selected(MeterIndex(pol->meterMode));
  loading = false;
  RefreshWindows(self);
}

bool PolicyPageState::ApplyListSelectionStyle() {
  if (!list_sv || !usage) {
    return false;
  }
  mx::ui::Node* root = list_sv->content();
  if (!root || root->children().size() != usage->policies.size()) {
    return false;
  }
  for (size_t i = 0; i < usage->policies.size(); ++i) {
    auto* btn = dynamic_cast<mx::ui::Button*>(root->children()[i].get());
    if (!btn) {
      return false;
    }
    const bool on = (usage->policies[i].id == selected_id);
    btn->variant(mx::ui::ButtonVariant::Secondary);
    if (on) {
      btn->bg(mx::ui::Theme::Active().accent);
      btn->text_color(mx::ui::Theme::Active().text_on_accent);
    }
    btn->Invalidate();
  }
  return true;
}

void PolicyPageState::Select(const std::shared_ptr<PolicyPageState>& self, const std::string& id) {
  selected_id = id;
  if (!ApplyListSelectionStyle()) {
    RefreshList(self);
  }
  LoadEditor(self);
  SyncAppsPick();
}

void PolicyPageState::CreateNew(const std::shared_ptr<PolicyPageState>& self) {
  if (!usage) {
    return;
  }
  UsagePolicy p;
  p.id = NewPolicyId();
  p.name = L"新策略";
  p.dailyLimitMinutes = 60;
  p.meterMode = "default";
  usage->policies.push_back(p);
  Select(self, p.id);
}

void PolicyPageState::DeleteSelected(const std::shared_ptr<PolicyPageState>& self) {
  if (!usage || selected_id.empty()) {
    return;
  }
  const std::string dead = selected_id;
  usage->policies.erase(
      std::remove_if(usage->policies.begin(), usage->policies.end(),
                     [&dead](const UsagePolicy& p) { return p.id == dead; }),
      usage->policies.end());
  for (size_t i = 0; i < usage->bindings.size();) {
    if (usage->bindings[i].policyId == dead) {
      usage->bindings.erase(usage->bindings.begin() + static_cast<std::ptrdiff_t>(i));
    } else {
      ++i;
    }
  }
  selected_id = usage->policies.empty() ? std::string() : usage->policies.front().id;
  RefreshList(self);
  LoadEditor(self);
  SyncAppsPick();
}

}  // namespace

void SetAppUsageWindowCallbacks(const AppUsageWindowCallbacks& cb) { g_cb = cb; }

void CloseAppUsageWindow() {
  if (g_session && g_session->window) {
    g_session->window->Close();
  }
  g_session.reset();
}

bool IsAppUsageWindowOpen() {
  return UsageHost() != nullptr && UsageHost()->hwnd() != nullptr;
}

bool ShowAppUsageToast(const std::wstring& text, AppToastKind kind) {
  mx::ui::Window* w = UsageHost();
  if (!w || !w->hwnd() || !IsWindowVisible(w->hwnd())) {
    return false;
  }
  w->ShowToast(MakeAppToast(text, kind));
  return true;
}

void ShowAppUsageWindow() {
  mx::async::EnsureUiProxy();

  if (IsAppUsageWindowOpen()) {
    HWND hwnd = UsageHost()->hwnd();
    if (IsIconic(hwnd)) {
      ShowWindow(hwnd, SW_RESTORE);
    }
    SetForegroundWindow(hwnd);
    return;
  }
  g_session.reset();
  g_session = std::make_unique<AppUsageSession>();
  if (g_cb.load) {
    g_cb.load(&g_session->usage, &g_session->apps, &g_session->fav_ids,
              &g_session->system_ids, &g_session->custom_ids);
  }

  g_session->window = std::make_unique<mx::ui::Window>();
  mx::ui::Window& window = *g_session->window;
  window.set_quit_on_close(false);

  mx::ui::Window::WindowOptions opt;
  opt.caption = false;
  opt.quit_on_close = false;
  opt.resizable = true;
  opt.topmost = false;
  opt.center_on_owner = false;
  opt.corner_radius = 8.f;
  opt.border_width = 1.f;
  opt.min_width = kMinW;
  opt.min_height = kMinH;
  if (!window.Create(L"应用管控", kWinW, kWinH, opt)) {
    g_session.reset();
    return;
  }
  window.set_theme("dark");

  UsageControlConfig& usage = g_session->usage;
  std::vector<ShortcutEntry>& apps = g_session->apps;

  auto root = std::make_unique<mx::ui::Column>();
  root->padding(0.f).spacing(0.f).fill_width().fill_height();

  auto* bar = new mx::ui::TitleBar();
  bar->title(L"应用管控");
  root->AddChild(std::unique_ptr<mx::ui::TitleBar>(bar));

  auto* tabs = new mx::ui::Tab();
  tabs->set_headers({L"应用列表", L"策略"}).fill_width().fill_height();

  // ----- Apps tab (matches prototype) -----
  auto apps_st = std::make_shared<AppsPageState>();
  apps_st->usage = &usage;
  apps_st->apps = &apps;
  apps_st->fav_ids = &g_session->fav_ids;
  apps_st->system_ids = &g_session->system_ids;
  apps_st->custom_ids = &g_session->custom_ids;
  apps_st->window = &window;

  auto* apps_page = new mx::ui::Column();
  apps_page->padding(14.f).spacing(10.f).fill_width().fill_height();

  auto* ah = new mx::ui::Label();
  ah->text(L"勾选应用后用批量按钮操作；一应用一条策略。有策略的排在前面。")
      .font_size(12.f)
      .color(mx::ui::Theme::Active().text_muted)
      .fill_width()
      .fixed_height(18.f);
  apps_page->AddChild(std::unique_ptr<mx::ui::Label>(ah));

  auto* tool = new mx::ui::Row();
  tool->spacing(8.f).fill_width().fixed_height(32.f).v_align(mx::ui::Align::Center);
  auto* search = new mx::ui::TextField();
  search->placeholder(L"搜索名称或路径").font_size(12.f).fill_width().fixed_height(32.f);
  search->on_change([apps_st](const std::wstring&) {
    apps_st->DeferUi([apps_st] { apps_st->RefreshList(apps_st); });
  });
  apps_st->search = search;
  tool->AddChild(std::unique_ptr<mx::ui::TextField>(search));

  auto* source_filter = new mx::ui::Combo();
  source_filter->items({L"全部", L"常用", L"系统", L"自定义"})
      .fixed_width(100.f)
      .fixed_height(32.f);
  source_filter->selected(0);
  source_filter->BindWindow(&window);
  source_filter->on_changed([apps_st](int) {
    apps_st->DeferUi([apps_st] { apps_st->RefreshList(apps_st); });
  });
  apps_st->source_filter = source_filter;
  tool->AddChild(std::unique_ptr<mx::ui::Combo>(source_filter));

  auto* filter = new mx::ui::Combo();
  filter->items({L"全部状态", L"已管控", L"未管控"}).fixed_width(110.f).fixed_height(32.f);
  filter->selected(0);
  filter->BindWindow(&window);
  filter->on_changed([apps_st](int) {
    apps_st->DeferUi([apps_st] { apps_st->RefreshList(apps_st); });
  });
  apps_st->filter = filter;
  tool->AddChild(std::unique_ptr<mx::ui::Combo>(filter));

  auto* count_lab = new mx::ui::Label();
  count_lab->text(L"0")
      .font_size(12.f)
      .color(mx::ui::Theme::Active().text_muted)
      .fixed_width(40.f)
      .fixed_height(24.f);
  apps_st->count_lab = count_lab;
  tool->AddChild(std::unique_ptr<mx::ui::Label>(count_lab));

  auto* man_toggle = MakeBtn(L"手动添加", 90.f, [apps_st] {
    if (!apps_st->man_card || !apps_st->man_toggle) {
      return;
    }
    const bool show = !apps_st->man_card->visible();
    apps_st->man_card->set_visible(show);
    apps_st->man_toggle->text(show ? L"收起" : L"手动添加");
    apps_st->man_toggle->Invalidate();
  });
  apps_st->man_toggle = man_toggle;
  tool->AddChild(std::unique_ptr<mx::ui::Button>(man_toggle));
  apps_page->AddChild(std::unique_ptr<mx::ui::Row>(tool));

  auto* batch_card = new mx::ui::Column();
  batch_card->padding(10.f).spacing(8.f).fill_width().hug_height();
  batch_card->bg(mx::ui::Theme::Active().surface);
  auto* batch_h = new mx::ui::Label();
  batch_h->text(L"批量操作").font_size(13.f).fill_width().fixed_height(22.f);
  batch_card->AddChild(std::unique_ptr<mx::ui::Label>(batch_h));

  auto* batch = new mx::ui::Row();
  batch->spacing(8.f).fill_width().fixed_height(32.f).v_align(mx::ui::Align::Center);

  // Fixed widths: labels change (count / 去全选) but layout stays stable.
  constexpr float kSelectBtnW = 110.f;
  constexpr float kBatchBtnW = 100.f;
  constexpr auto kBatchBtnStyle = mx::ui::ButtonVariant::Secondary;

  auto* select_btn = MakeBtn(L"全选（0）", kSelectBtnW, [apps_st] {
    apps_st->DeferUi([apps_st] { apps_st->ToggleSelectAllVisible(apps_st); });
  }, kBatchBtnStyle);
  apps_st->select_toggle = select_btn;
  batch->AddChild(std::unique_ptr<mx::ui::Button>(select_btn));

  auto* apply_btn = MakeBtn(
      L"应用策略", kBatchBtnW,
      [apps_st] {
        if (!apps_st->apply_btn) {
          return;
        }
        apps_st->ShowBatchApplyMenu(apps_st, apps_st->apply_btn);
      },
      kBatchBtnStyle);
  apps_st->apply_btn = apply_btn;
  batch->AddChild(std::unique_ptr<mx::ui::Button>(apply_btn));

  batch->AddChild(std::unique_ptr<mx::ui::Button>(MakeBtn(
      L"启用管控", kBatchBtnW, [apps_st] {
        if (!apps_st->selected || apps_st->selected->empty()) {
          apps_st->Toast(L"请先勾选应用");
          return;
        }
        apps_st->DeferUi([apps_st] { apps_st->SetEnabledOnSelected(apps_st, true); });
      }, kBatchBtnStyle)));
  batch->AddChild(std::unique_ptr<mx::ui::Button>(MakeBtn(
      L"关闭管控", kBatchBtnW, [apps_st] {
        if (!apps_st->selected || apps_st->selected->empty()) {
          apps_st->Toast(L"请先勾选应用");
          return;
        }
        apps_st->DeferUi([apps_st] { apps_st->SetEnabledOnSelected(apps_st, false); });
      }, kBatchBtnStyle)));
  batch->AddChild(std::unique_ptr<mx::ui::Button>(MakeBtn(
      L"解除管控", kBatchBtnW, [apps_st] {
        if (!apps_st->selected || apps_st->selected->empty()) {
          apps_st->Toast(L"请先勾选应用");
          return;
        }
        apps_st->DeferUi([apps_st] { apps_st->UnbindSelected(apps_st); });
      }, kBatchBtnStyle)));
  batch_card->AddChild(std::unique_ptr<mx::ui::Row>(batch));
  apps_page->AddChild(std::unique_ptr<mx::ui::Column>(batch_card));

  auto* apps_list = new mx::ui::ItemList();
  apps_list->row_height(88.f).row_padding(4.f).overscan(3).fill_width().fill_height();
  apps_list->item_template_factory([]() { return MakeAppListRowTemplate(); });
  apps_list->on_bind_item([apps_st](int index, mx::ui::Node& root,
                                      const mx::ui::ItemListRowState& state) {
    BindAppListRow(index, root, state, apps_st);
  });
  apps_st->app_list = apps_list;
  apps_page->AddChild(std::unique_ptr<mx::ui::ItemList>(apps_list));

  auto* man_card = new mx::ui::Column();
  man_card->padding(10.f).spacing(8.f).fill_width().hug_height();
  man_card->bg(mx::ui::Theme::Active().surface);
  man_card->set_visible(false);
  apps_st->man_card = man_card;
  auto* man_h = new mx::ui::Label();
  man_h->text(L"手动添加路径").font_size(13.f).fill_width().fixed_height(22.f);
  man_card->AddChild(std::unique_ptr<mx::ui::Label>(man_h));
  auto* man_tip = new mx::ui::Label();
  man_tip->text(L"扫描不到的程序可填 exe 完整路径加入应用列表，再套用策略。")
      .font_size(11.f)
      .color(mx::ui::Theme::Active().text_muted)
      .fill_width()
      .fixed_height(16.f);
  man_card->AddChild(std::unique_ptr<mx::ui::Label>(man_tip));

  auto* path_f = new mx::ui::TextField();
  path_f->placeholder(L"例如 C:\\Games\\foo\\foo.exe")
      .font_size(12.f)
      .fill_width()
      .fixed_height(32.f);
  man_card->AddChild(std::unique_ptr<mx::ui::TextField>(path_f));
  auto* name_f = new mx::ui::TextField();
  name_f->placeholder(L"显示名称（可空，默认用文件名）")
      .font_size(12.f)
      .fill_width()
      .fixed_height(32.f);
  man_card->AddChild(std::unique_ptr<mx::ui::TextField>(name_f));
  auto* man_actions = new mx::ui::Row();
  man_actions->spacing(8.f).fill_width().fixed_height(32.f).v_align(mx::ui::Align::Center);
  man_actions->AddChild(std::unique_ptr<mx::ui::Button>(MakeBtn(
      L"添加到应用列表", 140.f,
      [apps_st, path_f, name_f] {
        const std::wstring path = path_f->text();
        if (path.empty() || !apps_st->apps || !apps_st->usage) {
          return;
        }
        for (size_t i = 0; i < apps_st->apps->size(); ++i) {
          if (_wcsicmp((*apps_st->apps)[i].path.c_str(), path.c_str()) == 0) {
            return;
          }
        }
        ShortcutEntry sc;
        sc.path = path;
        sc.title = name_f->text();
        if (sc.title.empty()) {
          const size_t slash = path.find_last_of(L"\\/");
          sc.title = (slash == std::wstring::npos) ? path : path.substr(slash + 1);
        }
        apps_st->apps->push_back(sc);
        UsageCatalogApp c;
        c.title = sc.title;
        c.path = sc.path;
        c.manual = true;
        apps_st->usage->catalog.push_back(c);
        if (apps_st->custom_ids) {
          const std::string id = NormalizeUsageAppId(sc.path);
          if (!id.empty()) {
            bool found = false;
            for (size_t i = 0; i < apps_st->custom_ids->size(); ++i) {
              if ((*apps_st->custom_ids)[i] == id) {
                found = true;
                break;
              }
            }
            if (!found) {
              apps_st->custom_ids->push_back(id);
            }
          }
        }
        path_f->set_text(L"");
        name_f->set_text(L"");
        apps_st->RefreshList(apps_st);
        if (apps_st->window) {
          apps_st->window->ShowToast(
              MakeAppToast(L"已加入应用列表", AppToastKind::Info, 1.5f));
        }
      },
      mx::ui::ButtonVariant::Primary)));
  man_actions->AddChild(std::unique_ptr<mx::ui::Button>(MakeBtn(L"取消", 72.f, [apps_st] {
    if (!apps_st->man_card || !apps_st->man_toggle) {
      return;
    }
    apps_st->man_card->set_visible(false);
    apps_st->man_toggle->text(L"手动添加");
    apps_st->man_toggle->Invalidate();
  })));
  man_card->AddChild(std::unique_ptr<mx::ui::Row>(man_actions));
  apps_page->AddChild(std::unique_ptr<mx::ui::Column>(man_card));

  apps_st->RefreshList(apps_st);

  // ----- Policies tab (master-detail, matches prototype) -----
  auto pol_st = std::make_shared<PolicyPageState>();
  pol_st->usage = &usage;
  pol_st->window = &window;
  pol_st->apps_page = apps_st;
  if (!usage.policies.empty()) {
    pol_st->selected_id = usage.policies.front().id;
  }

  auto* pol_page = new mx::ui::Column();
  pol_page->padding(14.f).spacing(8.f).fill_width().fill_height();
  auto* ph = new mx::ui::Label();
  ph->text(L"策略只含：日时长、多时段、限制方式。不在此绑应用。")
      .font_size(12.f)
      .color(mx::ui::Theme::Active().text_muted)
      .fill_width()
      .fixed_height(18.f);
  pol_page->AddChild(std::unique_ptr<mx::ui::Label>(ph));

  auto* split = new mx::ui::Row();
  split->spacing(14.f).fill_width().fill_height();

  auto* left = new mx::ui::Column();
  left->spacing(8.f).fixed_width(220.f).fill_height();
  auto* left_head = new mx::ui::Row();
  left_head->spacing(8.f).fill_width().fixed_height(32.f).v_align(mx::ui::Align::Center);
  auto* left_title = new mx::ui::Label();
  left_title->text(L"策略").font_size(14.f).fill_width().fixed_height(28.f);
  left_head->AddChild(std::unique_ptr<mx::ui::Label>(left_title));
  left_head->AddChild(std::unique_ptr<mx::ui::Button>(
      MakeBtn(L"新建", 64.f, [pol_st] {
        pol_st->DeferUi([pol_st] { pol_st->CreateNew(pol_st); });
      })));
  left->AddChild(std::unique_ptr<mx::ui::Row>(left_head));
  auto* list_sv = new mx::ui::ScrollView();
  list_sv->fill_width().fill_height();
  pol_st->list_sv = list_sv;
  left->AddChild(std::unique_ptr<mx::ui::ScrollView>(list_sv));
  split->AddChild(std::unique_ptr<mx::ui::Column>(left));

  auto* right_wrap = new mx::ui::Column();
  right_wrap->spacing(8.f).fill_width().fill_height().weight(1.f);

  auto* empty_lab = new mx::ui::Label();
  empty_lab->text(L"点左侧「新建」创建第一条策略")
      .font_size(13.f)
      .color(mx::ui::Theme::Active().text_muted)
      .fill_width()
      .fixed_height(28.f);
  pol_st->empty_lab = empty_lab;
  right_wrap->AddChild(std::unique_ptr<mx::ui::Label>(empty_lab));

  auto* editor = new mx::ui::Column();
  editor->padding(12.f).spacing(10.f).fill_width().fill_height();
  editor->bg(mx::ui::Theme::Active().surface);
  pol_st->editor = editor;

  auto* editor_title = new mx::ui::Label();
  editor_title->text(L"策略内容").font_size(14.f).fill_width().fixed_height(24.f);
  editor->AddChild(std::unique_ptr<mx::ui::Label>(editor_title));

  auto* name_p = new mx::ui::TextField();
  name_p->placeholder(L"策略名称").fill_width().fixed_height(32.f);
  name_p->on_change([pol_st](const std::wstring& t) {
    if (pol_st->loading) {
      return;
    }
    if (UsagePolicy* p = pol_st->Selected()) {
      p->name = t.empty() ? L"未命名" : t;
      pol_st->RefreshList(pol_st);
      pol_st->SyncAppsPick();
    }
  });
  pol_st->name = name_p;
  editor->AddChild(std::unique_ptr<mx::ui::TextField>(name_p));

  auto* meta = new mx::ui::Row();
  meta->spacing(12.f).fill_width().fixed_height(56.f);
  auto* lim_col = new mx::ui::Column();
  lim_col->spacing(4.f).fixed_width(140.f).fill_height();
  auto* lim_lab = new mx::ui::Label();
  lim_lab->text(L"日时长（分）")
      .font_size(12.f)
      .color(mx::ui::Theme::Active().text_muted)
      .fill_width()
      .fixed_height(18.f);
  auto* limit_p = new mx::ui::TextField();
  limit_p->placeholder(L"60").fill_width().fixed_height(32.f);
  limit_p->on_change([pol_st](const std::wstring& t) {
    if (pol_st->loading) {
      return;
    }
    if (UsagePolicy* p = pol_st->Selected()) {
      int v = _wtoi(t.c_str());
      if (v < 0) {
        v = 0;
      }
      p->dailyLimitMinutes = v;
      pol_st->RefreshList(pol_st);
    }
  });
  pol_st->limit = limit_p;
  lim_col->AddChild(std::unique_ptr<mx::ui::Label>(lim_lab));
  lim_col->AddChild(std::unique_ptr<mx::ui::TextField>(limit_p));
  meta->AddChild(std::unique_ptr<mx::ui::Column>(lim_col));

  auto* meter_col = new mx::ui::Column();
  meter_col->spacing(4.f).fill_width().fill_height().weight(1.f);
  auto* meter_lab = new mx::ui::Label();
  meter_lab->text(L"限制方式")
      .font_size(12.f)
      .color(mx::ui::Theme::Active().text_muted)
      .fill_width()
      .fixed_height(18.f);
  auto* meter_p = new mx::ui::Combo();
  meter_p->items({L"跟随全局（前台）", L"仅前台", L"进程存活"})
      .fill_width()
      .fixed_height(32.f);
  meter_p->selected(0);
  meter_p->BindWindow(&window);
  meter_p->on_changed([pol_st](int idx) {
    if (pol_st->loading) {
      return;
    }
    if (UsagePolicy* p = pol_st->Selected()) {
      p->meterMode = MeterFromIndex(idx);
      pol_st->RefreshList(pol_st);
    }
  });
  pol_st->meter = meter_p;
  meter_col->AddChild(std::unique_ptr<mx::ui::Label>(meter_lab));
  meter_col->AddChild(std::unique_ptr<mx::ui::Combo>(meter_p));
  meta->AddChild(std::unique_ptr<mx::ui::Column>(meter_col));
  editor->AddChild(std::unique_ptr<mx::ui::Row>(meta));

  auto* win_head = new mx::ui::Row();
  win_head->spacing(8.f).fill_width().fixed_height(32.f).v_align(mx::ui::Align::Center);
  auto* win_lab = new mx::ui::Label();
  win_lab->text(L"可用时段")
      .font_size(12.f)
      .color(mx::ui::Theme::Active().text_muted)
      .fill_width()
      .fixed_height(24.f);
  win_head->AddChild(std::unique_ptr<mx::ui::Label>(win_lab));
  win_head->AddChild(std::unique_ptr<mx::ui::Button>(MakeBtn(L"添加时段", 90.f, [pol_st] {
    UsagePolicy* p = pol_st->Selected();
    if (!p) {
      return;
    }
    UsageTimeWindow w;
    w.startMinutes = 9 * 60;
    w.endMinutes = 12 * 60;
    p->windows.push_back(w);
    // 添加按钮不在 wins_sv 内，可同步刷新；列表高亮延后以免拆掉其它控件。
    pol_st->RefreshWindows(pol_st);
    pol_st->DeferUi([pol_st] { pol_st->RefreshList(pol_st); });
  })));
  editor->AddChild(std::unique_ptr<mx::ui::Row>(win_head));

  // 固定可视高度（勿用 fill_height：编辑区 flex 剩余常为 0，导致时段行“加了看不见”）
  auto* wins_sv = new mx::ui::ScrollView();
  wins_sv->fill_width().fixed_height(180.f);
  pol_st->wins_sv = wins_sv;
  editor->AddChild(std::unique_ptr<mx::ui::ScrollView>(wins_sv));

  auto* editor_foot = new mx::ui::Row();
  editor_foot->spacing(8.f).fill_width().fixed_height(36.f);
  editor_foot->AddChild(std::unique_ptr<mx::ui::Button>(MakeBtn(
      L"删除策略", 100.f,
      [pol_st] {
        // 删除按钮不在 list/wins 重建范围内，可直接删；Defer 仅保证与其它点击一致
        pol_st->DeferUi([pol_st] { pol_st->DeleteSelected(pol_st); });
      },
      mx::ui::ButtonVariant::Danger)));
  editor->AddChild(std::unique_ptr<mx::ui::Row>(editor_foot));

  right_wrap->AddChild(std::unique_ptr<mx::ui::Column>(editor));
  split->AddChild(std::unique_ptr<mx::ui::Column>(right_wrap));
  pol_page->AddChild(std::unique_ptr<mx::ui::Row>(split));

  pol_st->RefreshList(pol_st);
  pol_st->LoadEditor(pol_st);
  pol_st->SyncAppsPick();

  tabs->AddChild(std::unique_ptr<mx::ui::Column>(apps_page));
  tabs->AddChild(std::unique_ptr<mx::ui::Column>(pol_page));
  root->AddChild(std::unique_ptr<mx::ui::Tab>(tabs));

  auto* foot = new mx::ui::Row();
  foot->spacing(10.f).h_align(mx::ui::Align::Center).fill_width().fixed_height(48.f);
  foot->AddChild(std::unique_ptr<mx::ui::Button>(MakeBtn(
      L"保存", 100.f,
      [] {
        if (g_session && g_cb.save) {
          g_cb.save(g_session->usage);
        }
        ShowAppUsageToast(L"已保存", AppToastKind::Success);
      },
      mx::ui::ButtonVariant::Primary)));
  foot->AddChild(std::unique_ptr<mx::ui::Button>(MakeBtn(L"取消", 100.f, [] {
    if (mx::ui::Window* w = UsageHost()) {
      w->Defer([] { CloseAppUsageWindow(); });
    } else {
      CloseAppUsageWindow();
    }
  })));
  root->AddChild(std::unique_ptr<mx::ui::Row>(foot));

  window.SetRoot(std::move(root));

  HWND hwnd = window.hwnd();
  if (hwnd) {
    RECT rc = {};
    GetWindowRect(hwnd, &rc);
    const int ww = rc.right - rc.left;
    const int hh = rc.bottom - rc.top;
    const int sx = (GetSystemMetrics(SM_CXSCREEN) - ww) / 2;
    const int sy = (GetSystemMetrics(SM_CYSCREEN) - hh) / 2;
    SetWindowPos(hwnd, nullptr, sx, sy, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
    ShowWindow(hwnd, SW_SHOWNORMAL);
    SetForegroundWindow(hwnd);
  }
}

}  // namespace ui
}  // namespace family_shell
