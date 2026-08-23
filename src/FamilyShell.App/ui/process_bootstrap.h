#pragma once

namespace family_shell {
namespace ui {

// Hold Local\FamilyShell.App for the process lifetime. Returns false if another
// instance is already running (and tries to activate it).
bool AcquireAppSingleInstance();

void ReleaseAppSingleInstance();

// Release: always ensure watchdog is running unless --spawned-by-watchdog.
// Debug: only when --watchdog is passed (plain App.exe stays watchdog-free).
void EnsureWatchdogCompanion();

}  // namespace ui
}  // namespace family_shell
