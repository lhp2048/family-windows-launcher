#pragma once

#include <string>

namespace family_shell {
namespace ui {

struct MasterVolumeState {
  bool ok = false;
  bool muted = false;
  float level = 0.f;  // 0..1
  std::wstring device_name;
};

bool QueryMasterVolume(MasterVolumeState* out);
bool SetMasterVolumeLevel(float level);
bool SetMasterVolumeMuted(bool muted);
const wchar_t* VolumeTrayIconGlyph(const MasterVolumeState& state);

}  // namespace ui
}  // namespace family_shell
