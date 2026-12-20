/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: LicenseRef-KW-Game-Plugin */
#pragma once
#include <windows.h>
#include <cstdint>
#include <cstring>

namespace audio {
// Mapped PE32 only. No fixed game addresses, no executable-byte rewriting.
inline bool span(size_t size, size_t offset, size_t length) {
    return offset <= size && length <= size - offset;
}
inline bool text_equal(const unsigned char *image, size_t size, uint32_t rva, const char *text) {
    size_t length = std::strlen(text) + 1;
    return span(size, rva, length) && _stricmp(reinterpret_cast<const char *>(image + rva), text) == 0;
}
inline uintptr_t capture_slot(const unsigned char *image, size_t size) {
    if (!span(size, 0, sizeof(IMAGE_DOS_HEADER))) return 0;
    const auto *dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(image);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 0 ||
        !span(size, size_t(dos->e_lfanew), sizeof(IMAGE_NT_HEADERS32))) return 0;
    const auto *nt = reinterpret_cast<const IMAGE_NT_HEADERS32 *>(image + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_I386 ||
        nt->FileHeader.SizeOfOptionalHeader < sizeof(IMAGE_OPTIONAL_HEADER32) ||
        nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC ||
        nt->OptionalHeader.NumberOfRvaAndSizes <= IMAGE_DIRECTORY_ENTRY_IMPORT) return 0;
    auto dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress || !span(size, dir.VirtualAddress, dir.Size)) return 0;
    uintptr_t result = 0;
    bool ended = false;
    for (size_t off = 0; span(dir.Size, off, sizeof(IMAGE_IMPORT_DESCRIPTOR)); off += sizeof(IMAGE_IMPORT_DESCRIPTOR)) {
        const auto *d = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR *>(image + dir.VirtualAddress + off);
        if (!d->Name) { ended = true; break; }
        if (!text_equal(image, size, d->Name, "dsound.dll")) continue;
        if (!d->OriginalFirstThunk || !d->FirstThunk) return 0;
        for (size_t i = 0;; i += 4) {
            if (!span(size, size_t(d->OriginalFirstThunk) + i, 4) ||
                !span(size, size_t(d->FirstThunk) + i, 4)) return 0;
            uint32_t entry;
            std::memcpy(&entry, image + d->OriginalFirstThunk + i, 4);
            if (!entry) break;
            bool match = IMAGE_SNAP_BY_ORDINAL32(entry) ? IMAGE_ORDINAL32(entry) == 6 :
                (entry <= UINT32_MAX - 2 && text_equal(image, size, entry + 2, "DirectSoundCaptureCreate"));
            if (match) {
                if (result) return 0; // Ambiguous imports fail closed.
                result = reinterpret_cast<uintptr_t>(image + d->FirstThunk + i);
                if (result % 4) return 0;
            }
        }
    }
    return ended ? result : 0;
}
} // namespace audio
