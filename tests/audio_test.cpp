/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: LicenseRef-KW-Game-Plugin */
#include "../src/audio.cpp"
#include <cassert>
#include <fstream>
#include <iterator>
#include <vector>

static unsigned called;
static LPCGUID forwarded;
static HRESULT WINAPI native_stub(LPCGUID id, LPDIRECTSOUNDCAPTURE *, LPUNKNOWN) {
    ++called; forwarded = id; return DSERR_NODRIVER;
}
static unsigned reservations, writes;
static void KWF_CALL test_log(void *, const char *line) { std::printf("PLUGIN %s\n", line); }
static uint32_t KWF_CALL reserve_test(void *, const kwf_patch_edit *edits, uint32_t count, kwf_patch_report *) {
    assert(count == 1 && edits[0].length == 4);
    assert(!std::memcmp(reinterpret_cast<void *>(edits[0].address), edits[0].expected, 4));
    ++reservations; return KWF_OK;
}
static uint32_t KWF_CALL transact_test(void *, const kwf_patch_edit *edits, uint32_t count, uint32_t operation, kwf_patch_report *) {
    assert(count == 1 && operation == KWF_PATCH_APPLY && edits[0].length == 4);
    assert(!std::memcmp(reinterpret_cast<void *>(edits[0].address), edits[0].expected, 4));
    std::memcpy(reinterpret_cast<void *>(edits[0].address), edits[0].replacement, 4);
    ++writes; return KWF_OK;
}
static const kwf_patch_tools broker = {sizeof(broker), 1, nullptr, nullptr, nullptr, nullptr, reserve_test, transact_test};
static const void *KWF_CALL service_test(void *, const char *id, uint32_t major) {
    return !std::strcmp(id, KWF_PATCH_TOOLS_SERVICE) && major == 1 ? &broker : nullptr;
}
static std::vector<unsigned char> fixture() {
    std::vector<unsigned char> image(4096);
    auto *dos = reinterpret_cast<IMAGE_DOS_HEADER *>(image.data());
    dos->e_magic = IMAGE_DOS_SIGNATURE; dos->e_lfanew = 128;
    auto *nt = reinterpret_cast<IMAGE_NT_HEADERS32 *>(image.data() + 128);
    nt->Signature = IMAGE_NT_SIGNATURE;
    nt->FileHeader.Machine = IMAGE_FILE_MACHINE_I386;
    nt->FileHeader.SizeOfOptionalHeader = sizeof(IMAGE_OPTIONAL_HEADER32);
    nt->OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR32_MAGIC;
    nt->OptionalHeader.NumberOfRvaAndSizes = IMAGE_NUMBEROF_DIRECTORY_ENTRIES;
    nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT] = {512, 40};
    auto *d = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR *>(image.data() + 512);
    d->Name = 600; d->OriginalFirstThunk = 640; d->FirstThunk = 672;
    std::memcpy(image.data() + 600, "DSOUND.dll", 11);
    uint32_t entry = IMAGE_ORDINAL_FLAG32 | 6;
    std::memcpy(image.data() + 640, &entry, 4);
    return image;
}
int main(int argc, char **argv) {
    using audio::Transport;
    using audio::Mode;
    assert(audio::instance_transport(L"BTHHFENUM\\BthHFPAudio") == Transport::bluetooth);
    assert(audio::instance_transport(L"bthenum\\foo") == Transport::bluetooth);
    assert(audio::instance_transport(L"HDAUDIO\\FUNC_01") == Transport::wired);
    assert(audio::instance_transport(L"USB\\VID_1234") == Transport::wired);
    assert(audio::instance_transport(L"SWD\\MMDEVAPI\\...") == Transport::unknown);
    assert(audio::instance_transport(L"ROOT\\MEDIA") == Transport::unknown);
    assert(audio::instance_transport(L"") == Transport::unknown);
    for (auto policy : {Mode::preserve, Mode::automatic, Mode::explicit_device}) {
        for (auto device : {Transport::unknown, Transport::wired, Transport::bluetooth}) {
            assert(!audio::redirect(policy, device, false));
            bool want = policy == Mode::explicit_device || (policy == Mode::automatic && device == Transport::bluetooth);
            assert(audio::redirect(policy, device, true) == want);
        }
    }
    auto image = fixture();
    assert(audio::capture_slot(image.data(), image.size()) == reinterpret_cast<uintptr_t>(image.data() + 672));
    // Named imports, ordinal imports, ambiguous/unterminated/malformed tables.
    uint32_t entry = 720;
    std::memcpy(image.data() + 640, &entry, 4);
    std::memcpy(image.data() + 722, "DirectSoundCaptureCreate", 24);
    assert(audio::capture_slot(image.data(), image.size()));
    std::memcpy(image.data() + 644, &entry, 4);
    assert(!audio::capture_slot(image.data(), image.size()));
    image = fixture();
    auto *nt = reinterpret_cast<IMAGE_NT_HEADERS32 *>(image.data() + 128);
    nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].Size = 20;
    assert(!audio::capture_slot(image.data(), image.size()));
    image = fixture();
    auto *d = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR *>(image.data() + 512);
    d->OriginalFirstThunk = 4095;
    assert(!audio::capture_slot(image.data(), image.size()));
    assert(!audio::capture_slot(image.data(), 32));
    original = native_stub;
    mode = Mode::preserve;
    GUID id = {1, 2, 3, {}};
    LPDIRECTSOUNDCAPTURE object = nullptr;
    assert(capture(&id, &object, nullptr) == DSERR_NODRIVER && called == 1 && forwarded == &id);
    mode = Mode::automatic;
    assert(capture(&id, nullptr, nullptr) == DSERR_NODRIVER && called == 2);
    assert(capture(&id, &object, reinterpret_cast<LPUNKNOWN>(1)) == DSERR_NODRIVER && called == 3);
    // Exercise actual plugin prepare/activate on private fixture memory. The
    // fake broker is the only writer; no executable or system DLL is patched.
    HMODULE ds = LoadLibraryW(L"dsound.dll");
    assert(ds);
    auto entrypoint = GetProcAddress(ds, "DirectSoundCaptureCreate");
    assert(entrypoint);
    image = fixture();
    std::memcpy(image.data() + 672, &entrypoint, 4);
    kwf_host host = {};
    host.size = sizeof(host); host.abi_major = 1; host.capabilities = KWF_CAP_PATCHES;
    host.log = test_log; host.service = service_test;
    kwf_context ctx = {};
    ctx.size = sizeof(ctx); ctx.abi_major = 1; ctx.role = KWF_ROLE_RENDERED;
    ctx.plugin_module = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    ctx.game_image = reinterpret_cast<uintptr_t>(image.data()); ctx.game_image_size = static_cast<uint32_t>(image.size());
    ctx.host = &host;
    assert(prepare(&ctx) == KWF_OK && reservations == 1 && writes == 0);
    assert(!std::memcmp(image.data() + 672, &entrypoint, 4));
    assert(activate() == KWF_OK && writes == 1);
    assert(!std::memcmp(image.data() + 672, &replacement, 4));
    // A second provider cannot silently displace our/further foreign hook.
    assert(prepare(&ctx) == KWF_CONFLICT && reservations == 1 && writes == 1);
    ctx.role = KWF_ROLE_HEADLESS;
    assert(prepare(&ctx) == KWF_UNSUPPORTED);
    for (int n = 1; n < argc; ++n) {
        std::ifstream file(argv[n], std::ios::binary);
        assert(file);
        std::vector<unsigned char> raw{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
        assert(raw.size() > sizeof(IMAGE_DOS_HEADER));
        auto *dos = reinterpret_cast<const IMAGE_DOS_HEADER *>(raw.data());
        auto *headers = reinterpret_cast<const IMAGE_NT_HEADERS32 *>(raw.data() + dos->e_lfanew);
        std::vector<unsigned char> mapped(headers->OptionalHeader.SizeOfImage);
        assert(headers->OptionalHeader.SizeOfHeaders <= raw.size());
        std::memcpy(mapped.data(), raw.data(), headers->OptionalHeader.SizeOfHeaders);
        auto *section = IMAGE_FIRST_SECTION(headers);
        for (unsigned i = 0; i < headers->FileHeader.NumberOfSections; ++i) {
            assert(audio::span(raw.size(), section[i].PointerToRawData, section[i].SizeOfRawData));
            assert(audio::span(mapped.size(), section[i].VirtualAddress, section[i].SizeOfRawData));
            std::memcpy(mapped.data() + section[i].VirtualAddress, raw.data() + section[i].PointerToRawData, section[i].SizeOfRawData);
        }
        auto address = audio::capture_slot(mapped.data(), mapped.size());
        assert(address);
        std::printf("ENGINE %s capture_iat_rva=%08lx PASS\n", argv[n], static_cast<unsigned long>(address - reinterpret_cast<uintptr_t>(mapped.data())));
    }
    std::puts("PASS capture policy, import resolver, native argument forwarding, broker activation, foreign hook and headless guards");
}
