/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: LicenseRef-KW-Game-Plugin */
// Shares the exact device classifier with the plugin. Creates no audio streams.
#include "audio.cpp"
int main() {
    Apartment apartment;
    Com<IMMDeviceEnumerator> enumerator;
    if (!apartment.valid() || FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
        __uuidof(IMMDeviceEnumerator), reinterpret_cast<void **>(enumerator.out())))) return 1;
    Com<IMMDeviceCollection> devices;
    UINT count = 0;
    if (FAILED(enumerator->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, devices.out())) ||
        FAILED(devices->GetCount(&count)) || count > 256) return 2;
    std::puts("KW audio capture inventory v1 (read-only; no capture streams opened)");
    for (UINT i = 0; i < count; ++i) {
        Com<IMMDevice> device;
        GUID id;
        if (FAILED(devices->Item(i, device.out())) || !endpoint_guid(device.p, id)) continue;
        auto kind = transport(enumerator.p, device.p);
        wchar_t guid[40];
        StringFromGUID2(id, guid, 40);
        std::printf("CAPTURE guid=%ls transport=%s microphone=%u\n", guid,
            kind == audio::Transport::bluetooth ? "bluetooth" : kind == audio::Transport::wired ? "non-bluetooth-hardware" : "unknown",
            microphone(device.p) ? 1u : 0u);
    }
    return 0;
}
