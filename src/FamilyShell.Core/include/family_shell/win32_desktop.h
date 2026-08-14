#pragma once

namespace family_shell {

// Win32 helpers for normal-mode desktop control (v1).
class Win32Desktop {
 public:
  bool hideDesktopIcons(bool hide);
  bool hideTaskbar(bool hide);
  bool setBlackWallpaper(bool enable);
  bool disableDesktopContextMenu(bool disable);

  // Place hwnd at bottom of top-level Z-order (above desktop, under other apps).
  // Do NOT parent to wallpaper WorkerW — that layer cannot receive clicks.
  bool sendWindowToBottom(void* hwnd);

  // Detach from desktop layer (e.g. before destroy).
  bool detachFromDesktopLayer(void* hwnd);

  // Re-apply hideTaskbar if explorer recreated the tray (idempotent).
  bool reapplyTaskbarHidden();

  // Restore all desktop mutations tracked by this process session.
  bool restoreAll();
};

}  // namespace family_shell
