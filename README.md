# kw_plugin_audio

Game-local microphone routing for Kane's Wrath on Windows.

Licensed under **GNU GPL version 3 only**, with the same
[game interoperability permission](LICENSING.md) as the other KW plugins.
This experimental plugin is not yet included in KW Suite releases.

On Windows 10, opening a Bluetooth Hands-Free microphone switches a classic
headset away from A2DP Stereo. The game opens capture at startup even in the
observed menu-only runs. Tests confirmed that selecting the laptop microphone
instead restores Stereo output.

## Operation

`capture_policy=auto` redirects confirmed Bluetooth capture requests to an
active non-Bluetooth hardware microphone. It prefers Windows' existing console,
multimedia and communications defaults, then uses deterministic GUID order.
It does not change any Windows defaults. Normal non-Bluetooth input, playback,
focus fading, simulation and other applications are untouched.

The plugin resolves the game's DirectSoundCaptureCreate import (named or ordinal
6) from the PE import directory, then reserves/applies its four-byte replacement
through the modloader patch-tools service. It starts early, outside DllMain,
before engine constructors. COM/device queries happen only when the game creates
capture, on that calling thread, not every frame. No capture samples are read,
no audio recorded, and no system device/configuration is changed.

Bluetooth detection uses the endpoint/adapter device topology and PnP instance
ancestry, not localized friendly names. Unknown transport, unavailable metadata,
no suitable alternative or alternative-open failure preserves native capture.
Virtual/loopback endpoints are not automatically selected. Headless roles are
excluded. Existing foreign capture-import patches are preserved and reported.
The DLL does not replace `dsound.dll` or modify Tacitus.

## Configuration

Edit `plugins/kw_audio.ini` with the game closed, then restart:

- `capture_policy=auto`: redirect Bluetooth capture as described above.
- `capture_policy=preserve`: install no capture hook.
- `capture_policy=explicit`: use the active capture GUID in `capture_device`.
  The optional `kw_audio_devices.exe` lists GUIDs and classifications without
  opening streams. Explicit selection is an opt-in override, including when
  metadata cannot classify a device. Unavailable selections preserve native input.
- `diagnostics=1`: record route decisions and errors in `kw_framework.log`.

If you want to use the headset microphone for in-game voice, use `preserve` or
explicitly select it, accepting the headset's Hands-Free playback limitations.
Auto selects a different microphone for in-game voice as well as startup capture.
If no other microphone exists, auto does not disable voice/capture or force a
silent replacement. Another application opening the headset microphone can
still interrupt Stereo; this plugin cannot prevent that system-level limitation.
No hot-plug recovery for an already-open capture stream is implemented.

## Build and install

Linux prerequisites: GNU Make, GCC/G++, MinGW-w64 x86 C++17, and the sibling
`kw_modloader` SDK checkout. No proprietary game files are needed to compile.

```sh
make -j2
make check diagnostics
make bundle
```

`KWMOD_SDK_ROOT=/path/to/kw_modloader` selects another SDK location.
`make check` builds the test executable; run it under Windows or default-prefix
Wine. It accepts optional paths to engine images for read-only import checks.
`make bundle` produces an engine-relative plugin overlay in `build/bundle`.
With the game closed, copy its `plugins/` directory into `RetailExe/1.2/` beside
an installed current KW modloader. Keep existing plugins. Do not put these files
at the game's launcher root. No loader or `dsound.dll` is shipped in this overlay.
`make install DESTDIR=/dedicated/staging` stages an overlay, not a live game.

To disable: set `capture_policy=preserve` or manifest `enabled=0` and restart.
To remove: close the game and remove only `plugins/kw_audio.dll`,
`plugins/kw_audio.ini` and `plugins/kw_audio.kwplugin`.

## Qualification

Strict MinGW build passes. Tests cover routing modes, unknown devices, no
alternative, named/ordinal imports, malformed/ambiguous images and native
argument forwarding. The resolver finds the capture import in all three local
engine examples without hardcoded addresses. Native Bluetooth detection and
redirection passed on the affected Windows 10 machine on 2026-12-20: Samsung
Hands-Free was classified as Bluetooth, the laptop AMD Microphone Array as
non-Bluetooth hardware, and a Steam virtual microphone as unknown. The game's
capture request was redirected from Samsung to the array with HRESULT S_OK;
the tester confirmed audible Stereo with Bluetooth connected before launch.
This qualifies that setup, not all devices/drivers or already-open stream
hot-plug recovery. Wine results alone do not qualify Bluetooth hardware behavior.

Platform references:
[Windows Bluetooth profiles](https://learn.microsoft.com/en-us/windows-hardware/drivers/bluetooth/bluetooth-classic-audio),
[device roles](https://learn.microsoft.com/en-us/windows/win32/coreaudio/device-roles-for-directsound-applications),
[adapter topology](https://learn.microsoft.com/en-us/windows/win32/api/devicetopology/nf-devicetopology-iconnector-getdeviceidconnectedto).
