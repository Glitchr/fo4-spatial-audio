#include "spatial/device_monitor.h"

namespace fo4_spatial {

DeviceMonitor::DeviceMonitor(HANDLE hRebuildEvent) noexcept
    : hRebuildEvent_(hRebuildEvent) {}

HRESULT STDMETHODCALLTYPE DeviceMonitor::QueryInterface(REFIID riid, void** ppvObject) {
    if (ppvObject == nullptr) {
        return E_POINTER;
    }
    if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, __uuidof(IMMNotificationClient))) {
        *ppvObject = static_cast<IMMNotificationClient*>(this);
        AddRef();
        return S_OK;
    }
    *ppvObject = nullptr;
    return E_NOINTERFACE;
}

ULONG STDMETHODCALLTYPE DeviceMonitor::AddRef() {
    return refCount_.fetch_add(1u, std::memory_order_relaxed) + 1u;
}

ULONG STDMETHODCALLTYPE DeviceMonitor::Release() {
    const ULONG count = refCount_.fetch_sub(1u, std::memory_order_acq_rel) - 1u;
    if (count == 0u) {
        delete this;
    }
    return count;
}

HRESULT STDMETHODCALLTYPE DeviceMonitor::OnDeviceStateChanged(LPCWSTR, DWORD) {
    return S_OK;
}

HRESULT STDMETHODCALLTYPE DeviceMonitor::OnDeviceAdded(LPCWSTR) {
    return S_OK;
}

HRESULT STDMETHODCALLTYPE DeviceMonitor::OnDeviceRemoved(LPCWSTR) {
    return S_OK;
}

HRESULT STDMETHODCALLTYPE DeviceMonitor::OnDefaultDeviceChanged(
    EDataFlow flow, ERole role, LPCWSTR) {
    if (flow == eRender && (role == eConsole || role == eMultimedia)) {
        if (hRebuildEvent_ != nullptr) {
            SetEvent(hRebuildEvent_);
        }
    }
    return S_OK;
}

HRESULT STDMETHODCALLTYPE DeviceMonitor::OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) {
    return S_OK;
}

} // namespace fo4_spatial
