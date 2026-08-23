#include "ui/wifi_control.h"

#include <algorithm>
#include <vector>

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#include <shellapi.h>
#include <wlanapi.h>

#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "wlanapi.lib")
#pragma comment(lib, "Shell32.lib")

namespace family_shell {
namespace ui {
namespace {

bool AdapterPresent80211() {
  ULONG size = 15000;
  std::vector<BYTE> buf(size);
  ULONG flags = 0;
  PIP_ADAPTER_ADDRESSES addrs = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data());
  ULONG err = GetAdaptersAddresses(AF_UNSPEC, flags, nullptr, addrs, &size);
  if (err == ERROR_BUFFER_OVERFLOW) {
    buf.resize(size);
    addrs = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data());
    err = GetAdaptersAddresses(AF_UNSPEC, flags, nullptr, addrs, &size);
  }
  if (err != NO_ERROR) {
    return false;
  }
  for (PIP_ADAPTER_ADDRESSES p = addrs; p; p = p->Next) {
    if (p->IfType == IF_TYPE_IEEE80211 &&
        p->OperStatus != IfOperStatusNotPresent) {
      return true;
    }
  }
  return false;
}

void FillWlanDetails(WifiTrayState* out) {
  if (!out) {
    return;
  }
  HANDLE client = nullptr;
  DWORD version = 0;
  if (WlanOpenHandle(2, nullptr, &version, &client) != ERROR_SUCCESS) {
    return;
  }

  PWLAN_INTERFACE_INFO_LIST ifs = nullptr;
  if (WlanEnumInterfaces(client, nullptr, &ifs) != ERROR_SUCCESS || !ifs) {
    WlanCloseHandle(client, nullptr);
    return;
  }

  for (DWORD i = 0; i < ifs->dwNumberOfItems; ++i) {
    const WLAN_INTERFACE_INFO& info = ifs->InterfaceInfo[i];
    if (info.isState == wlan_interface_state_not_ready) {
      continue;
    }
    out->adapter_present = true;
    if (info.isState == wlan_interface_state_disconnected) {
      continue;
    }

    PWLAN_CONNECTION_ATTRIBUTES attrs = nullptr;
    DWORD attr_size = 0;
    WLAN_OPCODE_VALUE_TYPE value_type = wlan_opcode_value_type_invalid;
    const DWORD qerr = WlanQueryInterface(
        client, &info.InterfaceGuid, wlan_intf_opcode_current_connection, nullptr,
        &attr_size, reinterpret_cast<PVOID*>(&attrs), &value_type);
    if (qerr != ERROR_SUCCESS || !attrs) {
      continue;
    }
    if (attrs->isState == wlan_interface_state_connected) {
      out->connected = true;
      out->signal_quality = static_cast<int>(attrs->wlanAssociationAttributes.wlanSignalQuality);
      const DOT11_SSID& ssid = attrs->wlanAssociationAttributes.dot11Ssid;
      const size_t len = (std::min)(static_cast<size_t>(ssid.uSSIDLength),
                                    static_cast<size_t>(DOT11_SSID_MAX_LENGTH));
      out->ssid.clear();
      out->ssid.reserve(len);
      for (size_t b = 0; b < len; ++b) {
        out->ssid.push_back(static_cast<wchar_t>(
            static_cast<unsigned char>(ssid.ucSSID[b])));
      }
    }
    WlanFreeMemory(attrs);
    if (out->connected) {
      break;
    }
  }

  WlanFreeMemory(ifs);
  WlanCloseHandle(client, nullptr);
}

bool LaunchUri(const wchar_t* uri) {
  if (!uri || !*uri) {
    return false;
  }
  HINSTANCE r = ShellExecuteW(nullptr, L"open", uri, nullptr, nullptr, SW_SHOW);
  return reinterpret_cast<INT_PTR>(r) > 32;
}

}  // namespace

WifiTrayState g_cached_wifi;
DWORD g_defer_wlan_tick = 0;
constexpr DWORD kWlanDeferAfterResumeMs = 12000;

bool WlanQueryDeferred() {
  if (g_defer_wlan_tick == 0) {
    return false;
  }
  return GetTickCount() - g_defer_wlan_tick < kWlanDeferAfterResumeMs;
}

void DeferWifiQueryAfterResume() {
  g_defer_wlan_tick = GetTickCount();
}

bool QueryWifiTrayState(WifiTrayState* out) {
  if (!out) {
    return false;
  }
  *out = WifiTrayState{};
  out->adapter_present = AdapterPresent80211();
  if (!out->adapter_present) {
    g_cached_wifi = *out;
    return false;
  }
  if (WlanQueryDeferred()) {
    *out = g_cached_wifi;
    out->adapter_present = true;
    return true;
  }
  FillWlanDetails(out);
  g_cached_wifi = *out;
  return true;
}

bool HasWifiAdapter() {
  return AdapterPresent80211();
}

bool OpenSystemWifiList() {
  if (LaunchUri(L"ms-availablenetworks:")) {
    return true;
  }
  HINSTANCE r = ShellExecuteW(nullptr, L"open", L"explorer.exe",
                              L"ms-availablenetworks:", nullptr, SW_SHOW);
  if (reinterpret_cast<INT_PTR>(r) > 32) {
    return true;
  }
  return LaunchUri(L"ms-settings:network-wifi");
}

const wchar_t* WifiTrayIconGlyph(const WifiTrayState& state) {
  if (!state.adapter_present) {
    return L"\xE701";
  }
  if (!state.connected) {
    return L"\xE701";
  }
  if (state.signal_quality >= 75) {
    return L"\xE701";
  }
  if (state.signal_quality >= 35) {
    return L"\xE872";
  }
  return L"\xE874";
}

}  // namespace ui
}  // namespace family_shell
