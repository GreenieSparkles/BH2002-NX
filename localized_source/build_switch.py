#!/usr/bin/env python3
"""
Direct devkitA64 build script for BH2002-NX (no MSYS2 bash required).
Compiles src/**/*.cpp -> build/BH2002-NX.elf -> BH2002-NX.nro
"""
import os
import subprocess
import sys

ROOT = os.path.abspath(os.path.dirname(__file__))
DEVKITPRO = os.environ.get("DEVKITPRO", r"C:\devkitPro" if os.name == "nt" else "/opt/devkitpro")
if os.name == "nt" and DEVKITPRO.startswith("/opt/"):
    DEVKITPRO = r"C:\devkitPro"
_EXE = ".exe" if os.name == "nt" else ""
CXX = os.path.join(DEVKITPRO, "devkitA64", "bin", "aarch64-none-elf-g++" + _EXE)
NACPTOOL = os.path.join(DEVKITPRO, "tools", "bin", "nacptool" + _EXE)
ELF2NRO = os.path.join(DEVKITPRO, "tools", "bin", "elf2nro" + _EXE)
LIBNX = os.path.join(DEVKITPRO, "libnx")
PORTLIBS = os.path.join(DEVKITPRO, "portlibs", "switch")
SPECS = os.path.join(LIBNX, "switch.specs")

BUILD_DIR = os.path.join(ROOT, "build")
OUT_NRO = os.path.join(ROOT, "release", "switch", "BH2002-NX", "BH2002-NX.nro")

CXXFLAGS = [
    "-std=c++20",
    "-O2",
    "-Wall",
    "-Wno-unused-parameter",
    "-Wno-unused-variable",
    "-Wno-sign-compare",
    "-Wno-switch",
    "-march=armv8-a+crc+crypto",
    "-mtune=cortex-a57",
    "-mtp=soft",
    "-fPIE",
    "-ffunction-sections",
    "-fdata-sections",
    "-fno-exceptions",
    "-fno-rtti",
    "-D__SWITCH__",
    f"-I{os.path.join(ROOT, 'src')}",
    f"-I{os.path.join(LIBNX, 'include')}",
    f"-I{os.path.join(PORTLIBS, 'include')}",
]

LDFLAGS = [
    f"-specs={SPECS}",
    "-march=armv8-a+crc+crypto",
    "-mtune=cortex-a57",
    "-mtp=soft",
    "-fPIE",
    "-Wl,--gc-sections",
    f"-L{os.path.join(LIBNX, 'lib')}",
    f"-L{os.path.join(PORTLIBS, 'lib')}",
    "-lEGL",
    "-lGLESv2",
    "-lglapi",
    "-ldrm_nouveau",
    "-lnx",
    "-lm",
]

def find_sources():
    srcs = []
    for base, _, files in os.walk(os.path.join(ROOT, "src")):
        for fn in sorted(files):
            if fn.endswith(".cpp"):
                srcs.append(os.path.join(base, fn))
    return srcs

def main():
    os.makedirs(BUILD_DIR, exist_ok=True)
    os.makedirs(os.path.dirname(OUT_NRO), exist_ok=True)

    srcs = find_sources()
    if not srcs:
        print("ERROR: No .cpp files found under src/")
        sys.exit(1)

    objs = []
    for s in srcs:
        rel = os.path.relpath(s, ROOT).replace(os.sep, "_")
        obj = os.path.join(BUILD_DIR, rel + ".o")
        print(f"[CXX] {os.path.relpath(s, ROOT)}")
        cmd = [CXX, *CXXFLAGS, "-c", s, "-o", obj]
        r = subprocess.run(cmd, cwd=ROOT)
        if r.returncode != 0:
            sys.exit(r.returncode)
        objs.append(obj)

    elf = os.path.join(BUILD_DIR, "BH2002-NX.elf")
    print("[LD]  BH2002-NX.elf")
    ld_env = os.environ.copy()
    ld_env["DEVKITPRO"] = DEVKITPRO.replace("\\", "/")
    r = subprocess.run([CXX, *objs, *LDFLAGS, "-o", elf], cwd=ROOT, env=ld_env)
    if r.returncode != 0:
        sys.exit(r.returncode)

    nacp = os.path.join(BUILD_DIR, "BH2002-NX.nacp")
    print("[NACP] BH2002-NX.nacp")
    r = subprocess.run([NACPTOOL, "--create", "抢滩登陆2002", "Bonano 一个没有人看的UP主", "1.0", nacp], cwd=ROOT)
    if r.returncode != 0:
        sys.exit(r.returncode)

    print(f"[NRO] {OUT_NRO}")
    icon_path = os.path.join(ROOT, "icon.jpg")
    nro_cmd = [ELF2NRO, elf, OUT_NRO, f"--nacp={nacp}"]
    if os.path.exists(icon_path):
        nro_cmd.append(f"--icon={icon_path}")
    r = subprocess.run(nro_cmd, cwd=ROOT)
    if r.returncode != 0:
        sys.exit(r.returncode)

    sz = os.path.getsize(OUT_NRO)
    print(f"[OK] Built {OUT_NRO} ({sz:,} bytes)")

if __name__ == "__main__":
    main()
