/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: LicenseRef-KW-Game-Plugin */
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <mmsystem.h>
#include <dsound.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>
#include <devicetopology.h>
#include <cfgmgr32.h>
#include <kwf/plugin.h>
#include <kwf/patch_tools.h>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include "capture_policy.hpp"
#include "pe_capture.hpp"

namespace {
// Same property as PKEY_Device_InstanceId / DEVPKEY_Device_InstanceId.
// Older MinGW headers omit the PROPERTYKEY declaration; retain the exact
// Windows property identifier without requiring a newer SDK header.
constexpr PROPERTYKEY device_instance_id = {
    {0x78c34fc8, 0x104a, 0x4aca, {0x9e, 0xa4, 0x52, 0x4d, 0x52, 0x99, 0x6e, 0x57}}, 256};
template<class T> struct Com {
    T *p = nullptr;
    ~Com() { if (p) p->Release(); }
    T **out() { return &p; }
    T *operator->() const { return p; }
    Com() = default;
    Com(const Com &) = delete;
    Com &operator=(const Com &) = delete;
};
struct Apartment {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ~Apartment() { if (SUCCEEDED(hr)) CoUninitialize(); }
    bool valid() const { return SUCCEEDED(hr) || hr == RPC_E_CHANGED_MODE; }
};
using Capture = HRESULT (WINAPI *)(LPCGUID, LPDIRECTSOUNDCAPTURE *, LPUNKNOWN);
using GetId = HRESULT (WINAPI *)(LPCGUID, LPGUID);
const kwf_context *context;
const kwf_patch_tools *patches;
Capture original;
GetId get_id;
uintptr_t slot;
audio::Mode mode;
GUID explicit_guid;
bool diagnostics;
uint32_t replacement;
kwf_patch_edit edit;

void log(const char *message) { context->host->log(context->owner, message); }
void route_log(const char *reason, const GUID *from, const GUID *to, HRESULT hr) {
    if (!diagnostics) return;
    wchar_t a[40] = L"default", b[40] = L"unchanged";
    if (from) StringFromGUID2(*from, a, 40);
    if (to) StringFromGUID2(*to, b, 40);
    char line[240];
    std::snprintf(line, sizeof(line), "CAPTURE reason=%s requested=%ls selected=%ls result=0x%08lx",
                  reason, a, b, static_cast<unsigned long>(hr));
    log(line);
}
bool property_string(IMMDevice *device, REFPROPERTYKEY key, wchar_t *out, size_t count) {
    Com<IPropertyStore> props;
    if (FAILED(device->OpenPropertyStore(STGM_READ, props.out()))) return false;
    PROPVARIANT value;
    PropVariantInit(&value);
    bool ok = SUCCEEDED(props->GetValue(key, &value)) && value.vt == VT_LPWSTR && value.pwszVal &&
              std::wcslen(value.pwszVal) < count;
    if (ok) std::wcscpy(out, value.pwszVal);
    PropVariantClear(&value);
    return ok;
}
bool endpoint_guid(IMMDevice *device, GUID &id) {
    wchar_t text[64];
    return property_string(device, PKEY_AudioEndpoint_GUID, text, 64) && SUCCEEDED(CLSIDFromString(text, &id));
}
// The endpoint itself may be SWD/MMDEVAPI. Walk the real adapter's PnP ancestry.
// Unknown metadata never becomes an assumed non-Bluetooth device.
audio::Transport pnp_transport(IMMDevice *device) {
    wchar_t id[MAX_DEVICE_ID_LEN];
    if (!property_string(device, device_instance_id, id, MAX_DEVICE_ID_LEN)) return audio::Transport::unknown;
    auto result = audio::Transport::unknown;
    DEVINST node;
    if (CM_Locate_DevNodeW(&node, id, CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS)
        return audio::instance_transport(id);
    for (unsigned depth = 0; depth < 24; ++depth) {
        if (CM_Get_Device_IDW(node, id, MAX_DEVICE_ID_LEN, 0) != CR_SUCCESS) return audio::Transport::unknown;
        auto current = audio::instance_transport(id);
        if (current == audio::Transport::bluetooth) return current;
        if (current == audio::Transport::wired) result = current;
        DEVINST parent;
        if (CM_Get_Parent(&parent, node, 0) != CR_SUCCESS) return result;
        if (parent == node) return audio::Transport::unknown;
        node = parent;
    }
    return audio::Transport::unknown;
}
audio::Transport transport(IMMDeviceEnumerator *enumerator, IMMDevice *endpoint) {
    auto direct = pnp_transport(endpoint);
    if (direct == audio::Transport::bluetooth) return direct;
    Com<IDeviceTopology> topology;
    if (FAILED(endpoint->Activate(__uuidof(IDeviceTopology), CLSCTX_INPROC_SERVER, nullptr,
                                  reinterpret_cast<void **>(topology.out())))) return direct;
    UINT count = 0;
    if (FAILED(topology->GetConnectorCount(&count)) || !count || count > 16) return direct;
    auto result = direct;
    for (UINT i = 0; i < count; ++i) {
        Com<IConnector> connector;
        if (FAILED(topology->GetConnector(i, connector.out()))) continue;
        LPWSTR id = nullptr;
        if (FAILED(connector->GetDeviceIdConnectedTo(&id))) continue;
        Com<IMMDevice> adapter;
        HRESULT hr = enumerator->GetDevice(id, adapter.out());
        CoTaskMemFree(id);
        if (FAILED(hr)) continue;
        auto candidate = pnp_transport(adapter.p);
        if (candidate == audio::Transport::bluetooth) return candidate;
        if (candidate == audio::Transport::wired) result = candidate;
    }
    return result;
}
bool active(IMMDevice *device) {
    DWORD state = 0;
    return SUCCEEDED(device->GetState(&state)) && state == DEVICE_STATE_ACTIVE;
}
bool microphone(IMMDevice *device) {
    Com<IPropertyStore> props;
    if (FAILED(device->OpenPropertyStore(STGM_READ, props.out()))) return false;
    PROPVARIANT value;
    PropVariantInit(&value);
    bool ok = SUCCEEDED(props->GetValue(PKEY_AudioEndpoint_FormFactor, &value)) && value.vt == VT_UI4 &&
        (value.ulVal == Microphone || value.ulVal == Headset || value.ulVal == Handset);
    PropVariantClear(&value);
    return ok;
}
bool suitable(IMMDeviceEnumerator *e, IMMDevice *d, GUID &id) {
    return active(d) && microphone(d) && transport(e, d) == audio::Transport::wired && endpoint_guid(d, id);
}
bool select_device(LPCGUID requested, GUID &selected, const char *&reason) {
    Apartment apartment;
    if (!apartment.valid()) { reason = "com-unavailable"; return false; }
    Com<IMMDeviceEnumerator> enumerator;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                                __uuidof(IMMDeviceEnumerator), reinterpret_cast<void **>(enumerator.out())))) {
        reason = "enumerator-unavailable"; return false;
    }
    Com<IMMDeviceCollection> devices;
    UINT count = 0;
    if (FAILED(enumerator->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, devices.out())) ||
        FAILED(devices->GetCount(&count)) || count > 256) { reason = "enumeration-failed"; return false; }
    if (mode == audio::Mode::explicit_device) {
        for (UINT i = 0; i < count; ++i) {
            Com<IMMDevice> device;
            GUID id;
            if (SUCCEEDED(devices->Item(i, device.out())) && endpoint_guid(device.p, id) && IsEqualGUID(id, explicit_guid)) {
                selected = id; reason = "explicit-device"; return true;
            }
        }
        reason = "explicit-device-unavailable"; return false;
    }
    GUID resolved;
    // Resolve exactly the DirectSound default/voice-default role requested by
    // the game. The system communications default often differs from console.
    const GUID default_capture = {0xdef00001,0x9c6d,0x47ed,{0xaa,0xf1,0x4d,0xda,0x8f,0x2b,0x5c,0x03}};
    if (FAILED(get_id(requested ? requested : &default_capture, &resolved))) {
        reason = "request-unresolved"; return false;
    }
    auto requested_transport = audio::Transport::unknown;
    for (UINT i = 0; i < count; ++i) {
        Com<IMMDevice> device;
        GUID id;
        if (SUCCEEDED(devices->Item(i, device.out())) && endpoint_guid(device.p, id) && IsEqualGUID(id, resolved)) {
            requested_transport = transport(enumerator.p, device.p); break;
        }
    }
    if (!audio::redirect(mode, requested_transport, true)) {
        reason = requested_transport == audio::Transport::wired ? "non-bluetooth-preserved" : "transport-unknown-preserved";
        return false;
    }
    // Prefer the user's existing non-Bluetooth defaults before enumeration.
    for (ERole role : {eConsole, eMultimedia, eCommunications}) {
        Com<IMMDevice> device;
        if (SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eCapture, role, device.out())) &&
            suitable(enumerator.p, device.p, selected)) { reason = "bluetooth-to-default-microphone"; return true; }
    }
    // Deterministic GUID order for otherwise equivalent connected microphones.
    bool found = false;
    for (UINT i = 0; i < count; ++i) {
        Com<IMMDevice> device;
        GUID id;
        if (SUCCEEDED(devices->Item(i, device.out())) && suitable(enumerator.p, device.p, id) &&
            (!found || std::memcmp(&id, &selected, sizeof(id)) < 0)) { selected = id; found = true; }
    }
    reason = found ? "bluetooth-to-alternative-microphone" : "no-alternative-preserved";
    return found;
}
HRESULT WINAPI capture(LPCGUID requested, LPDIRECTSOUNDCAPTURE *out, LPUNKNOWN outer) {
    if (!out || outer || mode == audio::Mode::preserve) return original(requested, out, outer);
    GUID selected;
    const char *reason = "selection-failed";
    bool changed = false;
    try { changed = select_device(requested, selected, reason); }
    catch (...) { reason = "selection-exception-preserved"; }
    HRESULT hr = original(changed ? &selected : requested, out, outer);
    route_log(reason, requested, changed ? &selected : nullptr, hr);
    // Preserve native initialization if the alternative cannot actually open.
    if (changed && FAILED(hr)) {
        hr = original(requested, out, outer);
        route_log("alternative-open-failed-original-restored", requested, nullptr, hr);
    }
    return hr;
}
uint32_t KWF_CALL prepare(const kwf_context *ctx) {
    context = ctx;
    if (ctx->role != KWF_ROLE_RENDERED || sizeof(void *) != 4) return KWF_UNSUPPORTED;
    wchar_t path[MAX_PATH];
    DWORD length = GetModuleFileNameW(reinterpret_cast<HMODULE>(ctx->plugin_module), path, MAX_PATH);
    wchar_t *last = length && length < MAX_PATH ? std::wcsrchr(path, L'\\') : nullptr;
    if (!last || size_t(last + 1 - path) + 13 > MAX_PATH) return KWF_ERROR;
    std::wcscpy(last + 1, L"kw_audio.ini");
    wchar_t setting[64];
    GetPrivateProfileStringW(L"audio", L"capture_policy", L"auto", setting, 64, path);
    if (!_wcsicmp(setting, L"auto")) mode = audio::Mode::automatic;
    else if (!_wcsicmp(setting, L"preserve")) mode = audio::Mode::preserve;
    else if (!_wcsicmp(setting, L"explicit")) mode = audio::Mode::explicit_device;
    else { log("invalid capture_policy; plugin not activated"); return KWF_UNSUPPORTED; }
    diagnostics = GetPrivateProfileIntW(L"audio", L"diagnostics", 1, path) != 0;
    if (mode == audio::Mode::preserve) { log("capture policy preserve; no hooks installed"); return KWF_OK; }
    if (mode == audio::Mode::explicit_device) {
        GetPrivateProfileStringW(L"audio", L"capture_device", L"", setting, 64, path);
        if (FAILED(CLSIDFromString(setting, &explicit_guid)) || IsEqualGUID(explicit_guid, GUID_NULL)) {
            log("explicit capture requires a physical DirectSound capture GUID"); return KWF_UNSUPPORTED;
        }
    }
    patches = static_cast<const kwf_patch_tools *>(ctx->host->service(ctx->owner, KWF_PATCH_TOOLS_SERVICE, 1));
    if (!patches || patches->size < sizeof(*patches)) return KWF_UNSUPPORTED;
    slot = audio::capture_slot(reinterpret_cast<const unsigned char *>(ctx->game_image), ctx->game_image_size);
    HMODULE dsound = GetModuleHandleW(L"dsound.dll");
    if (!slot || !dsound) return KWF_UNSUPPORTED;
    static_assert(sizeof(original) == 4, "game plugin is x86");
    std::memcpy(&original, reinterpret_cast<const void *>(slot), 4);
    auto expected = GetProcAddress(dsound, "DirectSoundCaptureCreate");
    static_assert(sizeof(expected) == sizeof(original), "function pointer sizes");
    if (!expected || std::memcmp(&expected, &original, 4)) {
        log("capture import already redirected; foreign hook preserved"); return KWF_CONFLICT;
    }
    auto get = GetProcAddress(dsound, "GetDeviceID");
    std::memcpy(&get_id, &get, sizeof(get_id));
    if (!get_id) return KWF_UNSUPPORTED;
    replacement = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&capture));
    edit = {sizeof(edit), 4, slot, &original, &replacement};
    kwf_patch_report report = {};
    report.size = sizeof(report);
    auto result = patches->reserve_batch(ctx->owner, &edit, 1, &report);
    if (result == KWF_OK) log("capture import reserved; only game-owned capture calls affected; system defaults unchanged");
    return result;
}
uint32_t KWF_CALL activate() {
    if (!slot) return KWF_OK;
    kwf_patch_report report = {};
    report.size = sizeof(report);
    auto result = patches->transact(context->owner, &edit, 1, KWF_PATCH_APPLY, &report);
    if (result == KWF_OK) log("capture routing active; playback and focus behavior unchanged");
    return result;
}
const kwf_plugin plugin = {sizeof(plugin), 1, 0, KWF_ROLE_RENDERED, KWF_CAP_PATCHES, "audio", prepare, activate};
} // namespace
extern "C" KWF_EXPORT const kwf_plugin *KWF_CALL KwPluginQuery() { return &plugin; }
