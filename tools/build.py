#!/usr/bin/env python3
"""Pinned, fail-closed native build; Python 3.9+. No system installation."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
FIRM_NAME = "firmftp.firm"
sys.path.insert(0, str(ROOT / "tools"))
from verify_firm import FCRAM_CODE_HEAP_SIZE, FCRAM_IMAGE_BASE, verify
from memory_report import measure

def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()

def run(args, **kwargs):
    return subprocess.run([str(x) for x in args], check=True, **kwargs)

def source_files():
    if (ROOT/'libraries/dependencies.json').is_file():
        from dependencies import prepare
        prepare(ROOT)
    paths = [ROOT / "arm11/lvgl.mk"] + [ROOT / n for n in ("Makefile", "dependencies.json", "LICENSE.txt", "AGENTS.md", ".gitignore", ".gitattributes", ".gitmodules", ".clang-format", ".clang-format-ignore", "README.md")]
    for d in ("assets", "source", "include", "tools", "config", "libraries", "patches", "tests/host", "licenses", ".github"):
        paths += [p for p in (ROOT/d).rglob("*") if p.is_file() and "__pycache__" not in p.parts
                  and p.suffix != ".pyc" and p.name != ".DS_Store"]
    for cpu in ("arm9", "arm11"):
        paths += [ROOT/cpu/n for n in ("Makefile", cpu+".ld", cpu+".specs")]
    if any(p.is_symlink() for p in paths):
        raise RuntimeError("Build inputs must be regular workspace files")
    for p in paths:
        if p.name in ("m4.ini","ftp.ini","firmftp.ini") and p not in (ROOT/"config/legacy/ftp.ini",ROOT/"config/firmftp.ini"): raise RuntimeError("Private console inputs cannot enter source bundle")
        if p.suffix.lower() in ('.app','.cxi','.cia','.code') or p.name in ('aeskeydb.bin','boot9.bin','otp.bin','essential.exefs','main_type4.bin','stub_code.bin','stub_data.bin','database.bin','m3-auth.bin','m3-psk.txt') or p.name.startswith(('m3-auth-','m3-psk-')) or (p.name.startswith('nonce-') and p.suffix=='.used'):
            raise RuntimeError('Private console inputs are forbidden in build/source inputs')
    public_config((ROOT/'config/legacy/scan.ini').read_text())
    public_config((ROOT/'config/legacy/wifi.ini').read_text(), 'm3-preflight-v1')
    from setup_ftp import DEFAULTS
    if (ROOT/'config/legacy/ftp.ini').read_text()!=DEFAULTS: raise RuntimeError('Legacy FTP public config must contain blank credentials and fixed public defaults')
    from firmftp_config import DEFAULTS as UNIFIED_DEFAULTS
    if (ROOT/"config/firmftp.ini").read_text()!=UNIFIED_DEFAULTS: raise RuntimeError("Unified public config must contain blank credentials and safe defaults")
    return sorted(set(paths))

def public_config(text, schema='m2-v1'):
    expected={'schema':schema,'export_root':'sd:/ftp/','firmware_profile':'ar6014-nwm-11264',
              'allow_log_write':'0','ssid':'','scan_ssid_hex':''}
    if schema=='m3-preflight-v1': expected['wifi_auth']='passphrase'
    seen=set()
    for line in text.splitlines():
        if not line or line.startswith('#'): continue
        key,separator,value=line.partition('=')
        if not separator or key not in expected or key in seen or value!=expected[key]:
            raise RuntimeError('Example config must contain public defaults only; put private settings on SD')
        seen.add(key)
    if (seen-{'ssid','scan_ssid_hex'}!=set(expected)-{'ssid','scan_ssid_hex'} or
        len(seen & {'ssid','scan_ssid_hex'})!=1):
        raise RuntimeError('Incomplete or ambiguous public example configuration')

def source_identity():
    index = {str(p.relative_to(ROOT)): sha(p) for p in source_files()}
    digest = hashlib.sha256(json.dumps(index, sort_keys=True).encode()).hexdigest()
    return digest, index

def container_dispatch(argv):
    lock = json.loads((ROOT/"dependencies.json").read_text())["build_container"]
    if not shutil.which("container"):
        raise RuntimeError("Set DEVKITARM to devkitARM (GCC 16.1), and put firm_builder on PATH. See docs/TESTING.md.")
    images = json.loads(subprocess.check_output(["container", "image", "list", "--format", "json"]))
    if not any(i["configuration"]["name"] == lock["name"] and "sha256:"+i["id"] == lock["digest"] for i in images):
        raise RuntimeError("Pinned local container image unavailable. No image was fetched. See docs/TESTING.md.")
    run(["container", "run", "--rm", "-v", str(ROOT)+":/work", "-w", "/work", lock["name"], "python3", "tools/build.py"] + argv)

def doctor():
    arm = Path(os.environ["DEVKITARM"])
    if not (arm/"base_rules").is_file():
        raise RuntimeError("DEVKITARM/base_rules missing: use devkitARM, not a generic ARM GCC installation")
    names = {"compiler": str(arm/"bin/arm-none-eabi-gcc"), "linker": str(arm/"bin/arm-none-eabi-ld"),
             "objcopy": str(arm/"bin/arm-none-eabi-objcopy"), "make": "make", "python": sys.executable}
    result = {}
    for name, exe in names.items():
        out = subprocess.check_output([exe, "--version"], text=True).splitlines()[0]
        result[name] = out
    for name in ("firm_builder", "dma330as"):
        exe = shutil.which(name)
        if not exe: raise RuntimeError(name+" missing from PATH; see docs/TESTING.md")
        result[name] = {"sha256": sha(exe)}
    result["reference_container"] = json.loads((ROOT/"dependencies.json").read_text())["build_container"]
    print(json.dumps(result, indent=2))
    return result

def build(mode):
    out = ROOT/"build"/mode
    out.mkdir(parents=True, exist_ok=True)
    # Remove only the success sentinel before any operation that can fail.
    (out/"verified.json").unlink(missing_ok=True)
    versions = doctor()
    digest, index = source_identity()
    build_id = "firmftp-" + mode + "-" + digest[:12]
    generated = ROOT/"build/generated"
    generated.mkdir(parents=True, exist_ok=True)
    (generated/"build_id.h").write_text('#define FIRMFTP_BUILD_ID "'+build_id+'"\n#define FIRMFTP_SOURCE_SHORT "'+digest[:12]+'"\n')
    from update_ca import generate as generate_update_ca
    generate_update_ca(ROOT)
    from profile_header import generate
    generate(ROOT/'config/firmware-profiles.json',generated/'firmware_profile.h')
    for cpu in ("arm9", "arm11"):
        # Always rebuild: no stale flags, source, generated header, or mode.
        run(["make", "-B", "-j4", "-C", ROOT/cpu, "TARGET=firmftp", "PROJECT_ROOT="+str(ROOT),
             "FIRMFTP_FULL_REBUILD=1", "NO_DEBUG="+("1" if mode=="release" else "")])
    firm = out/FIRM_NAME
    run(["firm_builder", firm, "0x08000040", "0x1FF89034", "0x08000040", "0", ROOT/"arm9/firmftp9.bin",
         "0x1FF89000", "1", ROOT/"arm11/firmftp11.bin",
         "0x1FF00000", "1", ROOT/"arm11/firmftp11.dsp.bin",
         hex(FCRAM_IMAGE_BASE), "1", ROOT/"arm11/firmftp11.fcram.bin"])
    for cpu, n in (("arm9", "9"), ("arm11", "11")):
        for suffix in ("elf", "bin"):
            shutil.copyfile(ROOT/cpu/("firmftp"+n+"."+suffix), out/(cpu+"."+suffix))
        for suffix in ("map", "lst"):
            shutil.copyfile(ROOT/cpu/"build"/("firmftp"+n+"."+suffix), out/(cpu+"."+suffix))
    shutil.copyfile(ROOT/"arm11/firmftp11.dsp.bin", out/"arm11.dsp.bin")
    shutil.copyfile(ROOT/"arm11/firmftp11.fcram.bin", out/"arm11.fcram.bin")
    checked = verify(firm, out, expected_heap_size=FCRAM_CODE_HEAP_SIZE, require_timezone=True)
    for cpu,arch in (("arm9","v5TE"),("arm11","v6K")):
        attrs=subprocess.check_output([str(Path(os.environ["DEVKITARM"])/"bin/arm-none-eabi-readelf"),"-A",str(out/(cpu+".elf"))],text=True)
        if "Tag_CPU_arch: "+arch+"\n" not in attrs: raise RuntimeError(cpu+" CPU architecture mismatch")
        versions[cpu+"_attributes"]=attrs
    revision = subprocess.run(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True, capture_output=True)
    dirty = subprocess.run(["git", "status", "--porcelain"], cwd=ROOT, text=True, capture_output=True)
    artifact_names=[FIRM_NAME,"arm11.dsp.bin","arm11.fcram.bin"]+[cpu+"."+suffix for cpu in ("arm9","arm11") for suffix in ("elf","bin","map","lst")]
    manifest = {"build_id": build_id, "product": "firmftp", "runtime_config": "firmftp-v1", "configurable_export_root": False, "fixed_sd_root": True, "default_export_root": "sd:/", "startup_fixture": False, "mode": mode, "source_revision": revision.stdout.strip() if revision.returncode==0 else "UNBORN",
                "dirty": bool(dirty.stdout) or revision.returncode!=0, "build_input_sha256": digest,
                "input_hashes": index, "tools": versions, "validation": checked,
                "memory": measure((out/"arm9.elf").read_bytes(), (out/"arm11.elf").read_bytes()),
                "artifacts": {name: sha(out/name) for name in artifact_names}}
    (out/"verified.json").write_text(json.dumps(manifest, indent=2)+"\n")
    print("BUILD_VERIFIED " + build_id + " " + sha(firm))

def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("action", choices=("doctor", "build"))
    ap.add_argument("--mode", choices=("debug", "release"), default="debug")
    args = ap.parse_args()
    os.chdir(ROOT)
    if args.action == "build":
        (ROOT/"build"/args.mode/"verified.json").unlink(missing_ok=True)
    if args.action == "build":
        from timezone_data import prepare as prepare_timezone
        prepare_timezone(fetch=True)
    if not os.environ.get("DEVKITARM"):
        container_dispatch(sys.argv[1:])
    elif args.action == "doctor": doctor()
    else: build(args.mode)

if __name__ == "__main__":
    try: main()
    except (RuntimeError, ValueError, OSError, subprocess.CalledProcessError) as e:
        print("BUILD FAILED: " + str(e), file=sys.stderr)
        sys.exit(1)
