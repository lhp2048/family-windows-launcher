#pragma once

namespace family_shell {
namespace ui {

// Install an unhandled-exception filter that writes a minidump under
// %AppData%\FamilyShell\crashes\. Safe to call once at process startup.
void InstallCrashMinidumpHandler();

}  // namespace ui
}  // namespace family_shell
