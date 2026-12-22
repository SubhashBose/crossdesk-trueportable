/*
 * @Author: DI JUNKUN
 * @Date: 2026-12-13
 * Copyright (c) 2026 by DI JUNKUN, All Rights Reserved.
 */

#ifndef _AUDIO_ENDPOINT_DEFAULTS_H_
#define _AUDIO_ENDPOINT_DEFAULTS_H_

#include <windows.h>

#include <audioclient.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

#include <array>
#include <string>
#include <string_view>
#include <vector>

#include "../../vb_cable_endpoint.h"
#if CROSSDESK_PORTABLE
#include "portable/state_file.h"
#endif

namespace crossdesk::audio_defaults {

using Microsoft::WRL::ComPtr;
// One operation-specific field followed by the default device ID for each role.
using Snapshot = std::array<std::wstring, 4>;
inline constexpr wchar_t kKey[] = L"Software\\CrossDesk";
inline constexpr ERole kRoles[] = {eConsole, eMultimedia, eCommunications};

// Windows exposes endpoint enumeration in MMDevice. Its desktop policy COM
// interface sets a default for one role; the SDK does not declare that
// interface.
struct DeviceShareMode;
struct __declspec(uuid("f8679f50-850a-41cf-9c72-430f290290c8")) AudioPolicy : IUnknown {
  virtual HRESULT STDMETHODCALLTYPE GetMixFormat(PCWSTR, WAVEFORMATEX**) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetDeviceFormat(PCWSTR, INT, WAVEFORMATEX**) = 0;
  virtual HRESULT STDMETHODCALLTYPE ResetDeviceFormat(PCWSTR) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetDeviceFormat(PCWSTR, WAVEFORMATEX*, WAVEFORMATEX*) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetProcessingPeriod(PCWSTR, INT, INT64*, INT64*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetProcessingPeriod(PCWSTR, INT64*) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetShareMode(PCWSTR, DeviceShareMode*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetShareMode(PCWSTR, DeviceShareMode*) = 0;
  virtual HRESULT STDMETHODCALLTYPE GetPropertyValue(PCWSTR, INT, REFPROPERTYKEY, PROPVARIANT*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetPropertyValue(PCWSTR, INT, REFPROPERTYKEY, PROPVARIANT*) = 0;
  virtual HRESULT STDMETHODCALLTYPE SetDefaultEndpoint(PCWSTR, ERole) = 0;
};
struct __declspec(uuid("870af99c-171d-4f9e-af0d-e63df40c2bc9")) PolicyConfigClient;

struct Apartment {
  HRESULT result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
  ComPtr<IMMDeviceEnumerator> Devices() const {
    ComPtr<IMMDeviceEnumerator> devices;
    if (SUCCEEDED(result) || result == RPC_E_CHANGED_MODE)
      CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&devices));
    return devices;
  }
  ~Apartment() {
    if (SUCCEEDED(result)) CoUninitialize();
  }
};

inline std::wstring DeviceId(IMMDevice* device) {
  LPWSTR id = nullptr;
  if (FAILED(device->GetId(&id))) return {};
  std::wstring value(id);
  CoTaskMemFree(id);
  return value;
}

inline std::wstring CableEndpointId(IMMDeviceEnumerator* devices, EDataFlow flow) {
  ComPtr<IMMDeviceCollection> endpoints;
  UINT count = 0;
  if (FAILED(devices->EnumAudioEndpoints(flow, DEVICE_STATE_ACTIVE, &endpoints)) ||
      FAILED(endpoints->GetCount(&count)))
    return {};
  for (UINT i = 0; i < count; ++i) {
    ComPtr<IMMDevice> device;
    if (SUCCEEDED(endpoints->Item(i, &device)) && IsVbCableEndpoint(device.Get()))
      return DeviceId(device.Get());
  }
  return {};
}

inline bool SaveSnapshot(PCWSTR name, const Snapshot& snapshot) {
  std::wstring data;
  for (const auto& id : snapshot) {
    data.append(id);
    data.push_back(L'\0');
  }
#if CROSSDESK_PORTABLE
  return portable::state::Write(name, data.c_str(), (data.size() + 1) * sizeof(wchar_t));
#else
  return RegSetKeyValueW(HKEY_CURRENT_USER, kKey, name, REG_MULTI_SZ, data.c_str(),
                         static_cast<DWORD>((data.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
#endif
}

inline void DeleteSnapshot(PCWSTR name) {
#if CROSSDESK_PORTABLE
  portable::state::Remove(name);
#else
  RegDeleteKeyValueW(HKEY_CURRENT_USER, kKey, name);
#endif
}

inline Snapshot ReadSnapshot(PCWSTR name) {
  DWORD size = 0;
#if CROSSDESK_PORTABLE
  const auto saved = portable::state::Read(name);
  if (saved.size() < sizeof(wchar_t) || saved.size() > 128 * 1024) return {};
  size = static_cast<DWORD>(saved.size());
  std::vector<wchar_t> data(size / sizeof(wchar_t) + 1);
  saved.copy(reinterpret_cast<char*>(data.data()), size);
#else
  if (RegGetValueW(HKEY_CURRENT_USER, kKey, name, RRF_RT_REG_MULTI_SZ, nullptr, nullptr, &size) !=
          ERROR_SUCCESS ||
      size < sizeof(wchar_t) || size > 128 * 1024)
    return {};
  std::vector<wchar_t> data(size / sizeof(wchar_t) + 1);
  if (RegGetValueW(HKEY_CURRENT_USER, kKey, name, RRF_RT_REG_MULTI_SZ, nullptr, data.data(),
                   &size) != ERROR_SUCCESS)
    return {};
#endif
  std::wstring_view remaining(data.data(), size / sizeof(wchar_t));
  Snapshot result;
  for (auto& id : result) {
    auto end = remaining.find(L'\0');
    if (end == 0 || end == remaining.npos) return {};
    id = remaining.substr(0, end);
    remaining.remove_prefix(end + 1);
  }
  return result;
}

}  // namespace crossdesk::audio_defaults

#endif
