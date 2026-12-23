/* SPDX-FileCopyrightText: 2026 N.Leiten
 * SPDX-License-Identifier: LicenseRef-KW-Game-Plugin */
// Model older MinGW headers: the modern property name must not be visible
// when the plugin is compiled, even when the host SDK normally declares it.
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <initguid.h>
#include <mmdeviceapi.h>
#define PKEY_Device_InstanceId kw_audio_test_hidden_instance_id
#include <functiondiscoverykeys_devpkey.h>
#undef PKEY_Device_InstanceId
#include "../src/audio.cpp"
