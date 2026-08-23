#pragma once

#include <string>

namespace family_shell {
namespace ui {

struct WifiTrayState {
  bool adapter_present = false;
  bool connected = false;
  bool radio_on = true;
  int signal_quality = 0;  // 0..100 when connected
  std::wstring ssid;
};

bool QueryWifiTrayState(WifiTrayState* out);
bool HasWifiAdapter();
// Avoid blocking UI-thread paint on WlanOpenHandle right after system resume.
void DeferWifiQueryAfterResume();
bool OpenSystemWifiList();
const wchar_t* WifiTrayIconGlyph(const WifiTrayState& state);

}  // namespace ui
}  // namespace family_shell
