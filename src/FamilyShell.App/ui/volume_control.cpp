#include "ui/volume_control.h"

#include <algorithm>
#include <functional>
#include <objbase.h>

#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <functiondiscoverykeys_devpkey.h>
#include <propkey.h>
#include <propvarutil.h>

#pragma comment(lib, "Ole32.lib")

namespace family_shell {
namespace ui {
namespace {

bool EnsureCom() {
  static bool tried = false;
  static bool ok = false;
  if (tried) {
    return ok;
  }
  tried = true;
  const HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  ok = SUCCEEDED(hr) || hr == RPC_E_CHANGED_MODE || hr == S_FALSE;
  return ok;
}

struct AudioEndpoint {
  IMMDeviceEnumerator* enumerator = nullptr;
  IMMDevice* device = nullptr;
  IAudioEndpointVolume* volume = nullptr;

  ~AudioEndpoint() { Release(); }

  void Release() {
    if (volume) {
      volume->Release();
      volume = nullptr;
    }
    if (device) {
      device->Release();
      device = nullptr;
    }
    if (enumerator) {
      enumerator->Release();
      enumerator = nullptr;
    }
  }

  bool Open() {
    Release();
    if (!EnsureCom()) {
      return false;
    }
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                IID_PPV_ARGS(&enumerator)))) {
      return false;
    }
    if (FAILED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device))) {
      Release();
      return false;
    }
    if (FAILED(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr,
                                reinterpret_cast<void**>(&volume)))) {
      Release();
      return false;
    }
    return true;
  }
};

bool ReadDeviceName(IMMDevice* device, std::wstring* out) {
  if (!device || !out) {
    return false;
  }
  out->clear();
  IPropertyStore* store = nullptr;
  if (FAILED(device->OpenPropertyStore(STGM_READ, &store)) || !store) {
    return false;
  }
  PROPVARIANT var = {};
  PropVariantInit(&var);
  const HRESULT hr = store->GetValue(PKEY_Device_FriendlyName, &var);
  if (SUCCEEDED(hr) && var.vt == VT_LPWSTR && var.pwszVal) {
    *out = var.pwszVal;
  }
  PropVariantClear(&var);
  store->Release();
  return !out->empty();
}

bool WithDefaultEndpoint(const std::function<bool(AudioEndpoint*)>& fn) {
  if (!fn) {
    return false;
  }
  AudioEndpoint ep;
  if (!ep.Open()) {
    return false;
  }
  return fn(&ep);
}

}  // namespace

bool QueryMasterVolume(MasterVolumeState* out) {
  if (!out) {
    return false;
  }
  *out = MasterVolumeState{};
  bool ok = false;
  WithDefaultEndpoint([&](AudioEndpoint* ep) {
    float level = 0.f;
    BOOL muted = FALSE;
    if (FAILED(ep->volume->GetMasterVolumeLevelScalar(&level))) {
      return false;
    }
    if (FAILED(ep->volume->GetMute(&muted))) {
      return false;
    }
    out->level = std::clamp(level, 0.f, 1.f);
    out->muted = muted != FALSE;
    if (!ReadDeviceName(ep->device, &out->device_name)) {
      out->device_name = L"扬声器";
    }
    out->ok = true;
    ok = true;
    return true;
  });
  return ok;
}

bool SetMasterVolumeLevel(float level) {
  level = std::clamp(level, 0.f, 1.f);
  bool ok = false;
  WithDefaultEndpoint([&](AudioEndpoint* ep) {
    if (level > 0.f) {
      ep->volume->SetMute(FALSE, nullptr);
    }
    ok = SUCCEEDED(ep->volume->SetMasterVolumeLevelScalar(level, nullptr));
    return ok;
  });
  return ok;
}

bool SetMasterVolumeMuted(bool muted) {
  bool ok = false;
  WithDefaultEndpoint([&](AudioEndpoint* ep) {
    ok = SUCCEEDED(ep->volume->SetMute(muted ? TRUE : FALSE, nullptr));
    return ok;
  });
  return ok;
}

const wchar_t* VolumeTrayIconGlyph(const MasterVolumeState& state) {
  if (!state.ok || state.muted || state.level <= 0.001f) {
    return L"\xE74F";  // Volume mute
  }
  if (state.level < 0.34f) {
    return L"\xE992";  // Volume0
  }
  if (state.level < 0.67f) {
    return L"\xE993";  // Volume1
  }
  return L"\xE767";  // Volume3
}

}  // namespace ui
}  // namespace family_shell
