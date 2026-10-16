#!/usr/bin/env python3
"""Run actual portable diagnostic code under ASan/UBSan plus packaging tests."""
import json
import os
from pathlib import Path
import subprocess
import sys
from build import ROOT, source_identity

os.chdir(ROOT)
out=ROOT/"build/host"
out.mkdir(parents=True,exist_ok=True)
stamp=out/"verified.json"
stamp.unlink(missing_ok=True)
from dependencies import prepare
prepare(ROOT)
cc=os.environ.get("HOST_CC","cc")
from profile_header import generate
generate(ROOT/'config/firmware-profiles.json',ROOT/'build/generated/firmware_profile.h')
for layer in ("config", "log", "sdio", "panic", "wifi_config"):
    source=({"sdio":"source/sdio/m1_sdio.c","wifi_config":"source/radio/m2_config.c"}.get(layer)
            or "source/m0_"+layer+".c")
    subprocess.run([cc,"-std=c11","-g","-Wall","-Wextra","-Werror","-fsanitize=address,undefined","-fno-sanitize-recover=all",
                    "-fno-omit-frame-pointer","-Iinclude",source,"tests/host/test_"+layer+".c",
                    "-o",str(out/("test-"+layer))],check=True)
    subprocess.run([str(out/("test-"+layer))],check=True)
subprocess.run([cc,"-std=c11","-g","-Wall","-Wextra","-Werror","-fsanitize=address,undefined","-fno-sanitize-recover=all",
                "-fno-omit-frame-pointer","-Iinclude","-Ibuild/generated","-Ilibraries/tinycrypt/lib/include",
                *[str(p) for p in sorted((ROOT/'source/radio').glob('*.c'))],
                       "libraries/tinycrypt/lib/source/sha256.c","libraries/tinycrypt/lib/source/utils.c","tests/host/test_radio.c","-o",str(out/'test-radio')],check=True)
subprocess.run([str(out/'test-radio')],check=True)
subprocess.run([cc,"-std=c11","-g","-Wall","-Wextra","-Werror","-fsanitize=address,undefined","-fno-sanitize-recover=all",
                "-Iinclude","source/firmftp_config.c","source/radio/m2_config.c","source/ftp/ftp_config.c","source/ftp/ftp_time.c",
                "tests/host/test_firmftp_config.c","-o",str(out/'test-firmftp-config')],check=True)
subprocess.run([str(out/'test-firmftp-config')],check=True)
subprocess.run([cc,"-std=c11","-g","-Wall","-Wextra","-Werror","-fsanitize=address,undefined","-fno-sanitize-recover=all",
                "-Iinclude","source/event_log.c","tests/host/test_event_log.c","-o",str(out/'test-event-log')],check=True)
subprocess.run([str(out/'test-event-log')],check=True)
subprocess.run([cc,"-std=c11","-g","-Wall","-Wextra","-Werror","-fsanitize=address,undefined","-fno-sanitize-recover=all",
                "-fshort-enums","-DLOG_TEST_SHORT_ENUMS","-Iinclude","source/event_log.c","tests/host/test_event_log.c",
                "-o",str(out/'test-event-log-short-enums')],check=True)
subprocess.run([str(out/'test-event-log-short-enums')],check=True)
security=["source/security/m3_crypto.c","source/security/m3_auth.c","source/security/m3_unwrap.c",
          "libraries/mbedtls-sha1/library/sha1.c","libraries/mbedtls-sha1/library/aes.c","libraries/mbedtls-sha1/library/ctr_drbg.c"]
security += [str(p) for folder in ("source/wpa_upstream","source/wpa_port") for p in sorted((ROOT/folder).glob("*.c"))]
security += ["libraries/tinycrypt/lib/source/sha256.c","libraries/tinycrypt/lib/source/utils.c"]
ftp=[str(p) for p in sorted((ROOT/"source/ftp").glob("*.c"))]
network=[*ftp,*[str(p) for p in sorted((ROOT/'source/network').glob('*.c'))],
         *[str(p) for p in sorted((ROOT/'libraries/lwip/src/core').glob('*.c'))],
         *[str(p) for p in sorted((ROOT/'libraries/lwip/src/core/ipv4').glob('*.c'))],
         'libraries/lwip/src/netif/ethernet.c','tests/host/lwip_platform.c']
common=[cc,"-std=c11","-g","-Wall","-Wextra","-Werror","-fsanitize=address,undefined","-fno-sanitize-recover=all",
        "-fno-omit-frame-pointer","-Iinclude","-Ibuild/generated","-Ilibraries/mbedtls-sha1/include",
        "-Ilibraries/tinycrypt/lib/include","-Ilibraries/lwip/src/include","-Ilibraries/wpa_supplicant/src","-Ilibraries/wpa_supplicant/src/utils", "-Wno-unused-parameter",'-DMBEDTLS_CONFIG_FILE="m3_crypto_config.h"']
for layer, sources in (
    ('ftp_time',['source/ftp/ftp_time.c']),
    ('preflight',["source/radio/m2_config.c","source/radio/m2_wire.c","source/security/m3_wire.c","source/security/m3_preflight.c","source/security/m3_negative.c",*network]),
    ('wpa',[]),
    ('recovery',['source/network/recovery.c']),
    ('ip',network),
    ('stream',network),
    ('tcp',network),
    ('ftp_lwip',network),
    ('entropy',["source/security/m3_entropy.c","source/radio/m2_profile.c",
                "-DMBEDTLS_SELF_TEST"]),
    ('credentials',["source/security/m3_entropy.c","source/security/m3_credentials.c","source/security/m3_psk.c","source/radio/m2_profile.c"]),
):
    subprocess.run([*common,*security,*sources,'tests/host/test_'+layer+'.c','-o',str(out/('test-'+layer))],check=True)
    subprocess.run([str(out/('test-'+layer))],check=True)
subprocess.run([*common,'source/event_log.c','tests/host/test_log_rotation.c','-o',str(out/'test-log-rotation')],check=True)
subprocess.run([str(out/'test-log-rotation')],check=True)
subprocess.run([*common,'source/ftp/ftp.c','source/ftp/ftp_config.c','source/ftp/ftp_time.c',
                'tests/host/test_ftp.c','-o',str(out/'test-ftp')],check=True)
subprocess.run([str(out/'test-ftp')],check=True)
subprocess.run([*common,'source/ftp/ftp.c','source/ftp/ftp_config.c','source/ftp/ftp_time.c',
                'tests/host/test_upload.c','-o',str(out/'test-upload')],check=True)
subprocess.run([str(out/'test-upload')],check=True)
subprocess.run([cc,"-std=c2x","-g","-Wall","-Wextra","-Werror","-Wno-pointer-to-int-cast",
                "-fsanitize=address,undefined","-fno-sanitize-recover=all","-D__ARM11__",
                "-Iinclude","-Ilibraries/libn3ds/include","-Ilibraries/libn3ds/libraries",
                "-Ilibraries/libn3ds/source/arm9/fatfs","tests/host/test_ftp_storage.c",
                "source/ftp/ftp_config.c","source/ftp/ftp_time.c","-o",str(out/'test-ftp-storage')],check=True)
subprocess.run([str(out/'test-ftp-storage')],check=True)
subprocess.run([cc,"-std=c2x","-g","-Wall","-Wextra","-Werror","-Wno-pointer-to-int-cast",
                "-fsanitize=address,undefined","-fno-sanitize-recover=all","-D__ARM11__",
                "-Iinclude","-Ibuild/generated","-Ilibraries/libn3ds/include","-Ilibraries/libn3ds/libraries",
                "-Ilibraries/libn3ds/source/arm9/fatfs","tests/host/test_log_native.c",
                "source/event_log.c","source/arm11/ftp_storage.c","source/ftp/ftp_config.c","source/ftp/ftp_time.c","-o",str(out/'test-log-native')],check=True)
subprocess.run([str(out/'test-log-native')],check=True)
subprocess.run([cc,"-std=c2x","-g","-Wall","-Wextra","-Werror","-Wno-pointer-to-int-cast",
                "-fsanitize=address,undefined","-fno-sanitize-recover=all","-fshort-enums","-D__ARM11__",
                "-Iinclude","-Ibuild/generated","-Ilibraries/libn3ds/include","-Ilibraries/libn3ds/libraries",
                "-Ilibraries/libn3ds/source/arm9/fatfs","tests/host/test_log_native.c",
                "source/event_log.c","source/arm11/ftp_storage.c","source/ftp/ftp_config.c","source/ftp/ftp_time.c","-o",str(out/'test-log-native-short-enums')],check=True)
subprocess.run([str(out/'test-log-native-short-enums')],check=True)
subprocess.run([*common,'source/ftp/ftp.c' ,'source/ftp/ftp_config.c','source/ftp/ftp_time.c',
                'tests/host/m4_posix.c','-o',str(out/'m4-posix')],check=True)
subprocess.run([cc,"-std=c2x","-g","-Wall","-Wextra","-Werror","-fsanitize=address,undefined","-fno-sanitize-recover=all",
                "-D__ARM9__","-Ilibraries/libn3ds/source/arm9/fatfs","-Ilibraries/libn3ds/include","-Ilibraries/libn3ds/libraries",
                "tests/host/test_fs_handles.c","-o",str(out/'test-fs-handles')],check=True)
subprocess.run([str(out/'test-fs-handles')],check=True)
subprocess.run([cc,"-std=c11","-g","-Wall","-Wextra","-Werror","-fsanitize=address,undefined","-fno-sanitize-recover=all",
                "-Ilibraries/libn3ds/source/arm9/fatfs","-Ilibraries/libn3ds/libraries/fatfs/source",
                "tests/host/test_fatfs_root.c","libraries/libn3ds/libraries/fatfs/source/ff.c",
                "libraries/libn3ds/libraries/fatfs/source/ffunicode.c","-o",str(out/'test-fatfs-root')],check=True)
subprocess.run([str(out/'test-fatfs-root')],check=True)
subprocess.run([cc,"-std=c2x","-g","-Wall","-Wextra","-Werror","-fsanitize=address,undefined","-fno-sanitize-recover=all",
                "-D__ARM9__","-Ilibraries/libn3ds/include","-Ilibraries/libn3ds/libraries",
                "-Ilibraries/libn3ds/source/arm9/fatfs","-Ilibraries/libn3ds/libraries/fatfs/source",
                "tests/host/test_file_management_fs.c","libraries/libn3ds/libraries/fatfs/source/ff.c",
                "libraries/libn3ds/libraries/fatfs/source/ffunicode.c","-o",str(out/'test-file-management-fs')],check=True)
subprocess.run([str(out/'test-file-management-fs')],check=True)
env=dict(os.environ, PYTHONPATH=str(ROOT/"tools"))
subprocess.run([*common,'source/network/m3_stream.c','libraries/tinycrypt/lib/source/sha256.c',
                'libraries/tinycrypt/lib/source/utils.c','tests/host/stream_adapter.c',
                '-o',str(out/'stream-adapter')],check=True)
subprocess.run([sys.executable,"-m","unittest","discover","-s","tests/host","-p","test_*.py","-v"],env=env,check=True)
stamp.write_text(json.dumps({"build_input_sha256":source_identity()[0],"result":"HOST_TESTED", "sanitizers":"address,undefined"},indent=2)+"\n")
