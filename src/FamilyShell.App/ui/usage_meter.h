#pragma once

#include "family_shell/usage_control.h"

namespace family_shell {
namespace ui {

// Align with Family Guard agent: process wall-clock + visible covering windows.
// |foreground_add_seconds| is typically 30. Returns true if dayStats changed.
bool CreditUsageMeters(UsageControlConfig* usage, int foreground_add_seconds);

}  // namespace ui
}  // namespace family_shell
