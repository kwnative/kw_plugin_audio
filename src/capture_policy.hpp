/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: LicenseRef-KW-Game-Plugin */
#pragma once
#include <cwchar>
#include <cwctype>

namespace audio {
enum class Transport { unknown, wired, bluetooth };
enum class Mode { preserve, automatic, explicit_device };
inline bool starts(const wchar_t *s, const wchar_t *prefix) {
    while (*prefix) {
        if (std::towupper(*s++) != *prefix++) return false;
    }
    return true;
}
// Hardware instance/enumerator identifiers, never localized endpoint labels.
inline Transport instance_transport(const wchar_t *id) {
    if (starts(id, L"BTH") || starts(id, L"BLUETOOTH")) return Transport::bluetooth;
    if (starts(id, L"HDAUDIO\\") || starts(id, L"INTELAUDIO\\") ||
        starts(id, L"USB\\") || starts(id, L"PCI\\") || starts(id, L"ACPI\\"))
        return Transport::wired;
    return Transport::unknown;
}
inline bool redirect(Mode mode, Transport requested, bool alternative) {
    return alternative && (mode == Mode::explicit_device ||
           (mode == Mode::automatic && requested == Transport::bluetooth));
}
} // namespace audio
