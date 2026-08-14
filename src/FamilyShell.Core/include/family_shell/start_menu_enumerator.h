#pragma once

#include "family_shell/config.h"

#include <string>
#include <vector>

namespace family_shell {

// Resolve .lnk target path; returns empty if not a shortcut or resolve fails.
std::wstring ResolveShortcutTarget(const std::wstring& shortcutPath);

// True if shortcut launches a real application (exe/bat/cmd/com/msc), not docs/help/folders.
bool IsApplicationShortcut(const ShortcutEntry& shortcut);

// Enumerate Start Menu Programs (.lnk) from user + common folders.
// Keeps applications only; dedupes by resolved target. Max depth 4; max 200 entries.
std::vector<ShortcutEntry> EnumerateStartMenuShortcuts();

// Collapse duplicates in-place by resolved target (or path). Keeps first title.
void DeduplicateShortcuts(std::vector<ShortcutEntry>* shortcuts);

// Drop non-application entries (docs/help/uninstall/folders, etc.).
void FilterToApplicationShortcuts(std::vector<ShortcutEntry>* shortcuts);

}  // namespace family_shell
