#pragma once

#include <windows.h>
#include <mmdeviceapi.h>

#include <atomic>

namespace fo4_spatial {

// IMMNotificationClient listener signaling a rebuild event whenever the Windows
// default render endpoint changes (eConsole / eMultimedia).
class DeviceMonitor final : public IMMNotificationClient {
public:
    explicit DeviceMonitor(HANDLE hRebuildEvent) noexcept;
    ~DeviceMonitor() = default;

    // IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObject) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;

    // IMMNotificationClient
    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR pwstrDeviceId, DWORD dwNewState) override;
    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR pwstrDeviceId) override;
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR pwstrDeviceId) override;
    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(
        EDataFlow flow, ERole role, LPCWSTR pwstrDefaultDeviceId) override;
    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(
        LPCWSTR pwstrDeviceId, const PROPERTYKEY key) override;

private:
    std::atomic<ULONG> refCount_{1};
    HANDLE hRebuildEvent_ = nullptr;
};

} // namespace fo4_spatial
