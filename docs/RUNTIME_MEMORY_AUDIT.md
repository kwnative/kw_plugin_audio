# Runtime memory-access audit

Reviewed on 2026-12-23 alongside the UI, gameplay and pacing memory fixes.

The audio plugin contains no VirtualQuery, ReadProcessMemory,
WriteProcessMemory, IsBadReadPtr/IsBadWritePtr, native memory-query syscall
wrapper or equivalent recurring process-memory probe. Import discovery parses
the loader-provided image with bounded direct reads during preparation. The
original import is copied and checked once, then the loader owns its patch.

The runtime hook intercepts DirectSoundCaptureCreate. It resolves endpoint and
Bluetooth transport information only when the game asks to create a capture
device. It does not register a frame callback or run a device polling thread.
MMDevice/DirectSound/Configuration Manager calls here are required device
operations, not page-metadata queries. Replacing them with memcpy would not
provide their device-selection results.

There is no additional memory fix to apply. Native capture arguments, fallback
when an alternative device cannot open, headless refusal and foreign-hook
preservation remain unchanged. Audio routing needs current endpoint information;
an unversioned persistent device cache could miss connection/default changes.

`make check` builds `build/tests/audio_test.exe`; run it on Windows or in the
existing Wine prefix. Its policy, bounded import parser, native forwarding,
loader-owned activation and refusal tests passed on 2026-12-23. This synthetic
test does not replace the previously completed native Bluetooth-device test.
