#!/usr/bin/env python3
"""Build and run the checked host-test inventory under ASan/UBSan."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
from build import ROOT, source_identity
from host_test_inventory import validate_commands


def host_commands(cc, out):
    """Return ordered compiler/test commands; constructing the plan runs nothing.

    Keep per-target language modes, include ordering and feature flags here.
    Native bindings and portable tests intentionally have different requirements.
    """
    # Baseline diagnostics/sanitizers apply to every C target. Language mode,
    # native warning exceptions and ordered includes remain target-specific.
    shared_flags = [cc, '-g', '-Wall', '-Wextra', '-Werror',
                    '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                    '-fno-omit-frame-pointer']
    c11_flags = [*shared_flags, '-std=c11']
    c2x_flags = [*shared_flags, '-std=c2x']
    crypto_root = Path('libraries/tf-psa-crypto')
    crypto_flags = ['-Ilibraries/tf-psa-generated', '-Ilibraries/mbedtls-generated', '-Ilibraries/mbedtls/include', '-Ilibraries/mbedtls/library', '-DMBEDTLS_CONFIG_FILE="update_tls_config.h"',
                    *['-I' + str(crypto_root / folder) for folder in
                      ('include', 'core', 'dispatch', 'extras', 'platform',
                       'utilities', 'drivers/builtin/src', 'drivers/builtin/include',
                       'drivers/pqcp/include')],
                    '-DTF_PSA_CRYPTO_CONFIG_FILE="wifi_crypto_config.h"']
    digest_sources = ['source/digest.c', 'source/update_clock.c', 'source/crypto_entropy.c',
                      'tests/host/crypto_platform.c',
                      *[str(p) for p in sorted(crypto_root.rglob('*.c'))],
                      'libraries/tf-psa-generated/psa_crypto_driver_wrappers_no_static.c']
    commands = []
    for cpu in ('__ARM9__', '__ARM11__'):
        target = out / ('test-digest-' + cpu.strip('_').lower())
        commands.append([*c11_flags, '-Iinclude', *crypto_flags, '-D' + cpu, *digest_sources,
                         'tests/host/test_digest.c', '-o', str(target)])
        commands.append([str(target)])
    for layer in ("config", "log", "sdio", "panic", "wifi_config"):
        source={"sdio":"source/sdio/sdio.c","wifi_config":"source/radio/wifi_config.c",
                "config":"source/legacy_config.c","log":"source/snapshot_log.c",
                "panic":"source/platform_panic.c"}[layer]
        commands.append([*c11_flags,"-Iinclude",source,"tests/host/test_"+layer+".c",
                        "-o",str(out/("test-"+layer))])
        commands.append([str(out/("test-"+layer))])
    for trace_enabled in (0, 1):
        radio_target = out / ("test-radio-trace" if trace_enabled else "test-radio")
        commands.append([*c11_flags,"-DFIRMFTP_RADIO_TRACE="+str(trace_enabled),"-Iinclude","-Itests/host","-Ibuild/generated",*crypto_flags,
                        *[str(p) for p in sorted((ROOT/'source/radio').glob('*.c'))],
                               "source/event_log.c","source/nwm.c","source/nwm_keys.c",*digest_sources,"tests/host/test_radio.c","-o",str(radio_target)])
        commands.append([str(radio_target)])
    commands.append([*c11_flags,"-Iinclude",*crypto_flags,
                    "source/nwm.c","source/nwm_keys.c",*digest_sources,
                    "tests/host/test_nwm.c","-o",str(out/'test-nwm')])
    commands.append([str(out/'test-nwm')])

    commands.append([*c11_flags,"-Iinclude",*crypto_flags,
                    "source/system_save.c","source/nwm.c",*digest_sources,"tests/host/test_system_save.c",
                    "-o",str(out/'test-system-save')])
    commands.append([str(out/'test-system-save')])

    commands.append([*c2x_flags, *crypto_flags, "-D__ARM11__", "-Iinclude",
                     "-Ilibraries/libn3ds/include", "-Ilibraries/libn3ds/libraries",
                     "-Ilibraries/libn3ds/source/arm9/fatfs",
                     "tests/host/test_native_ipc.c", "source/ftp/ftp_time.c", "source/crypto_entropy.c",
                     "-o", str(out / "test-native-ipc")])
    commands.append([str(out / "test-native-ipc")])

    native_flags=[*c2x_flags,"-Wno-pointer-to-int-cast",
                  "-Iinclude","-Ibuild/generated",
                  "-Ilibraries/libn3ds/include","-Ilibraries/libn3ds/libraries",
                  "-Ilibraries/libn3ds/source/arm9/fatfs",*crypto_flags]
    commands.append([cc, '-Itests/host/runtime_native_shims', *native_flags[1:],
                     '-D__ARM11__', 'tests/host/test_new3ds.c',
                     '-o', str(out / 'test-new3ds')])
    commands.append([str(out / 'test-new3ds')])
    commands.append([*native_flags,'-D__ARM9__','-Wno-int-to-pointer-cast','-Wno-unused-parameter',
                    'tests/host/test_ipc_validate.c','source/arm9/ipc_validate.c',
                    '-o',str(out/'test-ipc-validate')])
    commands.append([str(out/'test-ipc-validate')])
    commands.append([*native_flags,'-D__ARM9__','tests/host/test_settings_store.c',
                    'source/settings.c','source/arm9/settings_store.c','-o',str(out/'test-settings-store')])
    commands.append([str(out/'test-settings-store')])
    commands.append([*native_flags,'-D__ARM9__','tests/host/test_screenshot_store.c',
                    'source/arm9/screenshot_store.c','-o',str(out/'test-screenshot-store')])
    commands.append([str(out/'test-screenshot-store')])
    commands.append([*native_flags,'-Itests/host','-D__ARM9__',*digest_sources,'source/update.c','source/arm9/update_store.c','tests/host/test_update_store.c','-o',str(out/'test-update-store')])
    commands.append([str(out/'test-update-store')])
    commands.append([*native_flags, '-D__ARM9__', '-Wno-int-to-pointer-cast',
                    'tests/host/test_nwm_dispatch.c', 'source/nwm.c', 'source/nwm_keys.c',
                    *digest_sources,
                    '-o', str(out/'test-nwm-dispatch')])
    commands.append([str(out/'test-nwm-dispatch')])
    commands.append([*native_flags, '-D__ARM9__',
                    *[s for s in digest_sources if s != 'tests/host/crypto_platform.c'],
                    'source/crypto_native.c', 'tests/host/test_crypto_arm9.c',
                    '-o', str(out/'test-crypto-arm9')])
    commands.append([str(out/'test-crypto-arm9')])


    for name,cpu,sources in (
        ('heap-guard','__ARM11__',['tests/host/test_heap_guard.c']),
        ('runtime-native','__ARM11__',['tests/host/test_runtime_native.c']),
        ('brightness-native','__ARM11__',['tests/host/test_brightness_native.c','source/brightness.c','source/nwm_keys.c']),
        ('ui-status-native','__ARM11__',['tests/host/test_ui_status_native.c']),
        ('sdio-native','__ARM11__',['tests/host/test_sdio_native.c']),
        ('saved-networks-native','__ARM11__',['tests/host/test_saved_networks_native.c','source/nwm_keys.c','source/touch_input.c']),
        ('nand-disk','__ARM9__',['tests/host/test_nand_disk.c']),
        ('nwm-loader','__ARM11__',['tests/host/test_nwm_loader.c','source/nwm.c','source/nwm_keys.c',
            'source/radio/radio_profile.c','source/radio/firmware_extract.c',
            *digest_sources])):
        shim_folder = {'sdio-native': 'sdio_native_shims', 'runtime-native': 'runtime_native_shims'}.get(name)
        shim_flags = ['-Itests/host/' + shim_folder] if shim_folder else []
        commands.append([cc,*shim_flags,*native_flags[1:],'-D'+cpu,*sources,'-o',str(out/('test-'+name))])
        commands.append([str(out/('test-'+name))])

    commands.append([*c11_flags,"-Iinclude",*crypto_flags,"source/firmftp_config.c","source/network/net_config.c","source/nwm_keys.c","source/radio/wifi_config.c","source/ftp/ftp_config.c","source/ftp/ftp_time.c",
                    "source/settings.c","tests/host/test_firmftp_config.c","-o",str(out/'test-firmftp-config')])
    commands.append([str(out/'test-firmftp-config')])
    commands.append([*c11_flags,"-Iinclude","source/settings.c","source/brightness.c",
                    "tests/host/test_settings.c","-o",str(out/'test-settings')])
    commands.append([str(out/'test-settings')])
    commands.append([*c11_flags,"-Iinclude","source/battery_guard.c","tests/host/test_battery_guard.c","-o",str(out/'test-battery-guard')])
    commands.append([str(out/'test-battery-guard')])
    commands.append([*c11_flags,"-Iinclude","tests/host/test_event_log.c","-o",str(out/'test-event-log')])
    commands.append([str(out/'test-event-log')])
    commands.append([*c11_flags,"-fshort-enums","-DLOG_TEST_SHORT_ENUMS","-Iinclude","tests/host/test_event_log.c",
                    "-o",str(out/'test-event-log-short-enums')])
    commands.append([str(out/'test-event-log-short-enums')])
    security=["source/security/wifi_crypto.c","source/security/wifi_auth.c","source/security/wifi_unwrap.c"]
    security += [str(p) for folder in ("source/wpa_upstream","source/wpa_port") for p in sorted((ROOT/folder).glob("*.c"))]
    security += digest_sources
    ftp=[str(p) for p in sorted((ROOT/"source/ftp").glob("*.c"))]
    network=[*ftp, "source/update_http.c", "source/update_ca.c",
             *[str(p) for p in sorted((ROOT/"libraries/mbedtls/library").glob("*.c"))],*[str(p) for p in sorted((ROOT/'source/network').glob('*.c'))],
             *[str(p) for p in sorted((ROOT/'libraries/lwip/src/core').glob('*.c'))],
             *[str(p) for p in sorted((ROOT/'libraries/lwip/src/core/ipv4').glob('*.c'))],
             *[str(p) for p in sorted((ROOT/'libraries/lwip/src/apps/mdns').glob('*.c'))],
             'libraries/lwip/src/apps/sntp/sntp.c', 'libraries/lwip/src/netif/ethernet.c','tests/host/lwip_platform.c']
    common=[*c11_flags,"-Iinclude","-Itests/host","-Ibuild/generated",
            *crypto_flags,"-Ilibraries/lwip/src/include","-Ilibraries/wpa_supplicant/src","-Ilibraries/wpa_supplicant/src/utils", "-Wno-unused-parameter"]
    commands.append([*common,*digest_sources,'source/update.c','source/update_http.c','tests/host/test_update.c','-o',str(out/'test-update')])
    commands.append([str(out/'test-update')])
    commands.append([*common,*digest_sources,'source/update.c','source/arm11/app_update.c','tests/host/test_app_update.c','-o',str(out/'test-app-update')])
    commands.append([str(out/'test-app-update')])
    commands.append([*common,'-D_POSIX_C_SOURCE=200809L',*digest_sources,
                     *[str(p) for p in sorted((ROOT/'libraries/mbedtls/library').glob('*.c'))],
                     'source/network/net_https.c','source/update_http.c','tests/host/https_transport.c',
                     '-o',str(out/'https-transport')])
    # The TLS library alone, with the updater's configuration: a Python test
    # pairs it with an OpenSSL server to exercise TLS 1.3 key updates.
    commands.append([*common,'-D_POSIX_C_SOURCE=200809L',*digest_sources,
                     *[str(p) for p in sorted((ROOT/'libraries/mbedtls/library').glob('*.c'))],
                     'tests/host/tls_key_update.c','-o',str(out/'tls-key-update')])
    for layer, sources in (
        ('ftp_time',['source/ftp/ftp_time.c']),
        ('timezone',['source/ftp/ftp_time.c']),
        ('preflight',['source/security/saved_networks.c',"source/radio/wifi_config.c","source/radio/radio_wire.c","source/security/wifi_wire.c","source/security/wifi_session.c",*network]),
        ('wpa',[]),
        ('recovery',['source/network/recovery.c']),
        ('ip',network),
        ('mdns',network),
        ('net_time',network),
        ('stream',network),
        ('tcp',network),
        ('ftp_lwip',network),
        ('entropy',["source/security/wifi_entropy.c","source/radio/radio_profile.c"]),
        ('credentials',["source/firmftp_config.c","source/settings.c","source/network/net_config.c","source/nwm_keys.c","source/radio/wifi_config.c","source/ftp/ftp_config.c","source/ftp/ftp_time.c","source/security/wifi_entropy.c","source/security/wifi_credentials.c","source/security/wifi_psk.c","source/radio/radio_profile.c"]),
    ):
        commands.append([*common,*security,*sources,'tests/host/test_'+layer+'.c','-o',str(out/('test-'+layer))])
        commands.append([str(out/('test-'+layer))])
    commands.append([str(out/'test-ftp_lwip'),'--static'])
    commands.append([str(out/'test-ftp_lwip'),'--passive-churn'])
    commands.append([
        *common, "source/arm11/app_lifecycle.c", "source/network/recovery.c",
        "tests/host/test_app_attempts.c", "-o", str(out/'test-app-attempts')])
    commands.append([str(out/'test-app-attempts')])
    for trace_enabled in (0, 1):
        target = out / ("test-app-radio-trace" if trace_enabled else "test-app-radio")
        commands.append([
            *common, "-DFIRMFTP_RADIO_TRACE=" + str(trace_enabled),
            "source/arm11/app_radio.c", "source/arm11/app_lifecycle.c",
            "source/network/recovery.c", "tests/host/test_app_radio.c",
            "-o", str(target)])
        commands.append([str(target)])
    commands.append([*common, 'source/touch_input.c', 'tests/host/test_touch_input.c', '-o', str(out/'test-touch-input')])
    commands.append([str(out/'test-touch-input')])
    lvgl_make = (ROOT / 'arm11/lvgl.mk').read_text()
    lvgl_files = lvgl_make.split('LVGL_FILES :=', 1)[1].split('LVGL_OBJECTS', 1)[0].replace('\\', '').split()
    thorvg_files = lvgl_make.split('THORVG_FILES :=', 1)[1].split('THORVG_OBJECTS', 1)[0].split()
    thorvg_objects = []
    for index, name in enumerate(thorvg_files):
        target = str(out / ('thorvg-%d.o' % index))
        thorvg_objects.append(target)
        commands.append([*shared_flags, '-Wno-unused-parameter', '-Wno-unused-function',
                         '-x', 'c++', '-std=c++17', '-fno-exceptions', '-fno-rtti',
                         '-DLV_CONF_INCLUDE_SIMPLE', '-Iinclude', '-Ilibraries/lvgl',
                         '-Ilibraries/lvgl/include', '-c', 'libraries/lvgl/src/' + name,
                         '-o', target])
    # LVGL leaves three inline conversion helpers unused with trimmed formats.
    # Keep other warnings fatal; do not patch imported rendering algorithms.
    commands.append([*common, '-Wno-unused-function', '-D_POSIX_C_SOURCE=200809L', '-DLV_CONF_INCLUDE_SIMPLE',
                     '-Ilibraries/lvgl', '-Ilibraries/lvgl/include', '-Ilibraries/lvgl/src',
                     *['libraries/lvgl/src/' + name for name in lvgl_files],
                     'source/settings.c', *[str(p) for p in sorted((ROOT/'source/ui').glob('app_ui*.c'))], 'tests/host/test_app_ui.c', *thorvg_objects,
                     '-lc++' if sys.platform == 'darwin' else '-lstdc++', '-lm', '-o', str(out/'test-app-ui')])
    commands.append([str(out/'test-app-ui')])
    # Include native main.c in a host harness so its actual private handoffs are
    # tested. Discard only the unused hardware entry path; referenced native
    # boundaries have explicit shims and all portable security/network code is real.
    app_sources = list(dict.fromkeys([
        *security, *network, "source/firmftp_config.c", "source/nwm_keys.c",
        "source/event_log.c", "source/service_log.c", "source/sdio/sdio.c", "source/brightness.c", "source/settings.c",
        "source/arm11/runtime_stats.c", "source/arm11/app_diagnostics.c", "source/arm11/app_lifecycle.c", "source/arm11/display_power.c", "source/battery_guard.c", "source/arm11/transfer_monitor.c",
        "source/arm11/app_network.c", "source/arm11/app_radio.c", "source/arm11/app_update.c", "source/update.c",
        *[str(p) for p in sorted(Path("source/radio").glob("*.c"))],
        *[str(p) for p in sorted(Path("source/security").glob("*.c"))],
    ]))
    section_gc = "-Wl,-dead_strip" if sys.platform == "darwin" else "-Wl,--gc-sections"
    commands.append([
        *common, "-std=c2x", "-O1", "-ffunction-sections", "-fdata-sections",
        "-D__ARM11__", "-DFIRMFTP_RADIO_TRACE=1", "-Wno-pointer-to-int-cast",
        "-Ilibraries/libn3ds/include", "-Ilibraries/libn3ds/libraries",
        "-Ilibraries/libn3ds/source/arm9/fatfs", "-DFIRMFTP_RUNTIME_STATS=1", *app_sources,
        "tests/host/test_app_lifecycle.c", section_gc,
        "-o", str(out / "test-app-lifecycle"),
    ])
    commands.append([str(out / "test-app-lifecycle")])

    commands.append([*common,'source/event_log.c','tests/host/test_log_rotation.c','-o',str(out/'test-log-rotation')])
    commands.append([str(out/'test-log-rotation')])
    commands.append([*common,*digest_sources,'source/ftp/ftp.c','source/ftp/ftp_failure.c','source/ftp/ftp_config.c','source/ftp/ftp_time.c',
                    'tests/host/test_ftp.c','-o',str(out/'test-ftp')])
    commands.append([str(out/'test-ftp')])
    commands.append([*common,*digest_sources,'source/ftp/ftp.c','source/ftp/ftp_failure.c','source/ftp/ftp_config.c','source/ftp/ftp_time.c',
                    'tests/host/test_upload.c','-o',str(out/'test-upload')])
    commands.append([str(out/'test-upload')])
    commands.append([*c2x_flags,"-Wno-pointer-to-int-cast",
                    "-D__ARM11__",*crypto_flags,
                    "-Iinclude","-Ilibraries/libn3ds/include","-Ilibraries/libn3ds/libraries",
                    "-Ilibraries/libn3ds/source/arm9/fatfs","tests/host/test_ftp_storage.c","source/settings.c",
                    "source/ftp/ftp_config.c","source/ftp/ftp_time.c","-o",str(out/'test-ftp-storage')])
    commands.append([str(out/'test-ftp-storage')])
    commands.append([*c2x_flags,"-Wno-pointer-to-int-cast",
                    "-D__ARM11__",
                    *crypto_flags,"-Iinclude","-Itests/host","-Ibuild/generated","-Ilibraries/libn3ds/include","-Ilibraries/libn3ds/libraries",
                    "-Ilibraries/libn3ds/source/arm9/fatfs","tests/host/test_log_native.c",
                    "source/settings.c","source/arm11/settings_native.c","source/event_log.c","source/arm11/ftp_storage.c","source/ftp/ftp_config.c","source/ftp/ftp_time.c","-o",str(out/'test-log-native')])
    commands.append([str(out/'test-log-native')])
    commands.append([*c2x_flags,"-Wno-pointer-to-int-cast",
                    "-fshort-enums","-D__ARM11__",
                    *crypto_flags,"-Iinclude","-Itests/host","-Ibuild/generated","-Ilibraries/libn3ds/include","-Ilibraries/libn3ds/libraries",
                    "-Ilibraries/libn3ds/source/arm9/fatfs","tests/host/test_log_native.c",
                    "source/settings.c","source/arm11/settings_native.c","source/event_log.c","source/arm11/ftp_storage.c","source/ftp/ftp_config.c","source/ftp/ftp_time.c","-o",str(out/'test-log-native-short-enums')])
    commands.append([str(out/'test-log-native-short-enums')])
    commands.append([*c2x_flags,"-Wno-pointer-to-int-cast",
                    "-DFIRMFTP_RADIO_TRACE=1","-D__ARM11__",
                    *crypto_flags,"-Iinclude","-Itests/host","-Ibuild/generated","-Ilibraries/libn3ds/include","-Ilibraries/libn3ds/libraries",
                    "-Ilibraries/libn3ds/source/arm9/fatfs","tests/host/test_log_native.c",
                    "source/settings.c","source/arm11/settings_native.c","source/event_log.c","source/arm11/ftp_storage.c","source/ftp/ftp_config.c","source/ftp/ftp_time.c","-o",str(out/'test-log-native-debug')])
    commands.append([str(out/'test-log-native-debug')])
    commands.append([*common,*digest_sources,'source/ftp/ftp.c','source/ftp/ftp_failure.c' ,'source/ftp/ftp_config.c','source/ftp/ftp_time.c',
                    'tests/host/ftp_posix.c','-o',str(out/'ftp-posix')])
    commands.append([*c2x_flags,"-D__ARM9__","-Iinclude","-Ilibraries/libn3ds/source/arm9/fatfs","-Ilibraries/libn3ds/include","-Ilibraries/libn3ds/libraries",
                    "tests/host/test_fs_handles.c","-o",str(out/'test-fs-handles')])
    commands.append([str(out/'test-fs-handles')])
    commands.append([*c11_flags,"-Ilibraries/libn3ds/source/arm9/fatfs","-Ilibraries/libn3ds/libraries/fatfs/source",
                    "tests/host/test_fatfs_root.c","libraries/libn3ds/libraries/fatfs/source/ff.c",
                    "libraries/libn3ds/libraries/fatfs/source/ffunicode.c","-o",str(out/'test-fatfs-root')])
    commands.append([str(out/'test-fatfs-root')])
    commands.append([*c11_flags,"-Ilibraries/libn3ds/source/arm9/fatfs","-Ilibraries/libn3ds/libraries/fatfs/source",
                    "tests/host/test_fatfs_geometry.c","libraries/libn3ds/libraries/fatfs/source/ff.c",
                    "libraries/libn3ds/libraries/fatfs/source/ffunicode.c","-o",str(out/'test-fatfs-geometry')])
    commands.append([str(out/'test-fatfs-geometry')])
    commands.append([*c11_flags,"-Ilibraries/libn3ds/source/arm9/fatfs","-Ilibraries/libn3ds/libraries/fatfs/source",
                    "tests/host/test_fatfs_space.c","libraries/libn3ds/libraries/fatfs/source/ffunicode.c",
                    "-o",str(out/'test-fatfs-space')])
    commands.append([str(out/'test-fatfs-space')])
    commands.append([*c2x_flags,"-D__ARM9__","-Iinclude","-Ilibraries/libn3ds/include","-Ilibraries/libn3ds/libraries",
                    "-Ilibraries/libn3ds/source/arm9/fatfs","-Ilibraries/libn3ds/libraries/fatfs/source",
                    "tests/host/test_file_management_fs.c","libraries/libn3ds/libraries/fatfs/source/ff.c",
                    "libraries/libn3ds/libraries/fatfs/source/ffunicode.c","-o",str(out/'test-file-management-fs')])
    commands.append([str(out/'test-file-management-fs')])
    commands.append([*common,'source/network/test_stream.c',*digest_sources,'tests/host/stream_adapter.c',
                    '-o',str(out/'stream-adapter')])
    commands.append([*c2x_flags, '-D__ARM11__', '-Iinclude', '-Ibuild/generated',
                     '-Ilibraries/libn3ds/include', '-Ilibraries/libn3ds/libraries',
                     '-Ilibraries/libn3ds/source/arm9/fatfs',
                     'source/timezone.c', 'tests/host/test_timezone_native.c',
                     '-o', str(out/'test-timezone-native')])
    commands.append([str(out/'test-timezone-native')])
    for command in commands:
        if any(Path(arg).name in ('settings.c', 'ftp_time.c', 'firmftp_config.c') for arg in command):
            command[-2:-2] = ['-Ibuild/generated', 'source/timezone.c']
    return commands


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--list', action='store_true',
                        help='validate and print the C test inventory without compiling')
    args = parser.parse_args(argv)
    os.chdir(ROOT)
    out = ROOT / 'build/host'
    cc = os.environ.get('HOST_CC', 'cc')
    stamp = out / 'verified.json'
    if not args.list:
        out.mkdir(parents=True, exist_ok=True)
        stamp.unlink(missing_ok=True)
    commands = host_commands(cc, out)
    inventory = validate_commands(ROOT, out, cc, commands)
    if args.list:
        print(json.dumps(inventory, indent=2))
        return

    from timezone_data import prepare as prepare_timezone
    prepare_timezone(fetch=True)
    from dependencies import prepare
    prepare(ROOT)
    from update_ca import generate as generate_update_ca
    generate_update_ca(ROOT)
    from profile_header import generate
    generate(ROOT / 'config/firmware-profiles.json',
             ROOT / 'build/generated/firmware_profile.h')
    # Dependency preparation may create selected source trees on a fresh
    # checkout. Rebuild and validate the exact commands we will execute.
    commands = host_commands(cc, out)
    inventory = validate_commands(ROOT, out, cc, commands)
    # ASan defaults differ across hosts (notably macOS versus Linux). Keep
    # expired stack-owner checks enabled for C tests and Python-driven helpers.
    env = dict(os.environ)
    options = env.get('ASAN_OPTIONS', '')
    env['ASAN_OPTIONS'] = (options + ':' if options else '') + 'detect_stack_use_after_return=1'
    for command in commands:
        subprocess.run(command, env=env, check=True)
    env['PYTHONPATH'] = str(ROOT / 'tools')
    subprocess.run([sys.executable, '-m', 'unittest', 'discover',
                    '-s', 'tests/host', '-p', 'test_*.py', '-v'],
                   env=env, check=True)
    stamp.write_text(json.dumps({
        'build_input_sha256': source_identity()[0],
        'result': 'HOST_TESTED',
        'sanitizers': 'address,undefined',
        'c_inventory': inventory,
    }, indent=2) + '\n')


if __name__ == '__main__':
    main()
