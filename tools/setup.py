#!/usr/bin/env python3
"""setup.py - check everything the Turok port needs to build, and say exactly what is missing.

    python3 tools/setup.py                  check everything; fail if the PC + 3DS .3dsx build (tools/build.sh) cannot run
    python3 tools/setup.py --for pc         exit 1 only if something the PC build needs is missing
    python3 tools/setup.py --for 3ds        ... the 3DS .3dsx build
    python3 tools/setup.py --for release    ... the self-contained CIA + .3dsx (make -f Makefile.3ds release)
    python3 tools/setup.py --get-cia-tools  download makerom + bannertool into tools/3ds-cia/ (GitHub releases,
                                            SHA-256 checked), then check
    python3 tools/setup.py --fix-rom FILE   copy a .z64/.v64/.n64 dump of the US v1.2 cartridge to
                                            ./baserom.us.v12.z64 in the byte order the build reads, then check

Nothing is installed without you asking: the script prints the install command for your system and stops.
`tools/setup.sh` is the same thing for a shell without python3 on PATH yet.

Primary platform: Debian/Ubuntu (and WSL2 Ubuntu on Windows). Fedora, Arch and macOS get the equivalent
commands, untested. The PC build is 32-bit x86 (-m32, the N64's pointer width), so it needs a multilib
toolchain and the i386 builds of SDL2/GL/EGL; macOS cannot build 32-bit x86 at all.
"""
import argparse
import hashlib
import os
import platform
import shutil
import struct
import subprocess
import sys
import tarfile
import tempfile
import urllib.request
import zipfile
import zlib

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
ROM = os.path.join(ROOT, "baserom.us.v12.z64")

# The cartridge dump this port is built and tested against: Turok: Dinosaur Hunter (USA) v1.2,
# header game code NTUE, version byte 0x02, big-endian (.z64) order.
ROM_SIZE = 8 * 1024 * 1024
ROM_SHA1 = "c7ed00dee20f4235823bcf50d32fa5d6862d6fce"
ROM_CRC32 = 0x8C3BBC00
ROM_HDR_CRC = (0x2F700DCD, 0x176CC5C9)

CIA_TOOLS = {
    "makerom": ("https://github.com/3DSGuy/Project_CTR/releases/download/makerom-v0.19.0/"
                "makerom-v0.19.0-ubuntu_x86_64.zip",
                "287b809dec064e0ad597e3d272c49ecb7eed41693d5ee6fef9d8a8aa24c2497e"),
    "bannertool": ("https://github.com/carstene1ns/3ds-bannertool/releases/download/1.2.3/"
                   "bannertool-1.2.3-linux.tar.gz",
                   "748519d200519db18e9fd00c332ac32f5411e41230258291e89953a76c1f7155"),
}

# What each target needs. A check belongs to the groups named; `--for X` fails only on X's groups.
# "packs" (numpy, Pillow, tex3ds) is required by no target: without it the texture packs are skipped and the
# game decodes the N64 textures at run time. "optional" never fails anything.
NEEDS = {
    "pc": {"core", "pc", "rom"},
    "3ds": {"core", "3ds", "rom"},
    "release": {"core", "3ds", "pc", "release", "rom"},
    "default": {"core", "pc", "3ds", "rom"},   # what a plain `tools/build.sh` (PC + 3DS .3dsx) needs
}


def os_family():
    s = platform.system()
    if s == "Darwin":
        return "macos"
    if s == "Windows":
        return "windows"
    rel = ""
    try:
        rel = open("/proc/version").read().lower()
    except OSError:
        pass
    ids = ""
    try:
        for line in open("/etc/os-release"):
            if line.startswith(("ID=", "ID_LIKE=")):
                ids += " " + line.split("=", 1)[1].strip().strip('"').lower()
    except OSError:
        pass
    fam = "linux"
    if any(k in ids for k in ("debian", "ubuntu")):
        fam = "debian"
    elif any(k in ids for k in ("fedora", "rhel", "centos")):
        fam = "fedora"
    elif "arch" in ids:
        fam = "arch"
    return fam + ("-wsl" if "microsoft" in rel else "")


FAM = os_family()
BASE = FAM.replace("-wsl", "")

# Install hints per family: (debian, fedora, arch, macos). None = not applicable there.
PKG = {
    "git":       ("git", "git", "git", "xcode-select --install"),
    "python3":   ("python3", "python3", "python", "brew install python"),
    "numpy":     ("python3-numpy", "python3-numpy", "python-numpy", "python3 -m pip install numpy"),
    "pillow":    ("python3-pil", "python3-pillow", "python-pillow", "python3 -m pip install pillow"),
    "gcc32":     ("gcc-multilib libc6-dev-i386", "glibc-devel.i686 libgcc.i686", "lib32-glibc lib32-gcc-libs", None),
    "g++32":     ("g++-multilib", "libstdc++-devel.i686", "lib32-gcc-libs", None),
    "sdl2-dev":  ("libsdl2-dev", "SDL2-devel", "sdl2", None),
    "sdl2-32":   ("libsdl2-2.0-0:i386", "SDL2.i686", "lib32-sdl2", None),
    "gl-32":     ("libgl1:i386 libgl1-mesa-dri:i386", "mesa-libGL.i686 mesa-dri-drivers.i686", "lib32-mesa", None),
    "egl-32":    ("libegl1:i386 libegl-mesa0:i386", "mesa-libEGL.i686", "lib32-mesa", None),
    "gbm-32":    ("libgbm1:i386", "mesa-libgbm.i686", "lib32-mesa", None),
    "osmesa-32": ("libosmesa6:i386", "mesa-libOSMesa.i686", "lib32-mesa", None),
    "blender":   ("blender", "blender", "blender", "brew install --cask blender"),
    "pip":       ("python3-pip", "python3-pip", "python-pip", None),
    "imagemagick": ("imagemagick", "ImageMagick", "imagemagick", "brew install imagemagick"),
}


class Report:
    def __init__(self):
        self.rows = []      # (group, name, ok, detail, fix)

    def add(self, group, name, ok, detail="", fix=None):
        self.rows.append((group, name, ok, detail, fix))
        mark = "ok     " if ok else ("MISSING" if group != "optional" else "absent ")
        print(f"  [{mark}] {name:<34} {detail}")

    def missing(self, groups):
        return [r for r in self.rows if not r[2] and (r[0] in groups or r[0] == "core")]


def run(cmd, **kw):
    try:
        p = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, **kw)
        return p.returncode, p.stdout
    except OSError as e:
        return 127, str(e)


def pkg_hint(*keys):
    """The install line for this system for the given PKG keys."""
    col = {"debian": 0, "fedora": 1, "arch": 2, "macos": 3}.get(BASE)
    if col is None:
        return "install: " + ", ".join(keys)
    items = [PKG[k][col] for k in keys if PKG[k][col]]
    if not items:
        return None
    if BASE == "macos":
        return " && ".join(items)
    cmd = {"debian": "sudo apt install", "fedora": "sudo dnf install", "arch": "sudo pacman -S --needed"}[BASE]
    return cmd + " " + " ".join(items)


# --------------------------------------------------------------------------------------------------------------
def check_core(r):
    print("core")
    r.add("core", "git", shutil.which("git") is not None, shutil.which("git") or "", pkg_hint("git"))
    v = sys.version_info
    r.add("core", "python3 >= 3.8", v >= (3, 8), platform.python_version(), pkg_hint("python3"))
    sub = os.path.join(ROOT, "third_party", "3ds-updater", "src", "updater_3ds.cpp")
    r.add("release", "submodule third_party/3ds-updater", os.path.exists(sub),
          "checked out" if os.path.exists(sub) else "not checked out (the 3DS self-updater)",
          "git submodule update --init")


def link_test(tmp, compiler, src_ext, libs):
    src = os.path.join(tmp, "t." + src_ext)
    with open(src, "w") as f:
        f.write("#include <stdio.h>\nint main(void){puts(\"ok\");return 0;}\n" if src_ext == "c" else
                "#include <string>\n#include <cstdio>\nint main(){std::string s(\"ok\");std::puts(s.c_str());return 0;}\n")
    cmd = [compiler, "-m32", src, "-o", os.path.join(tmp, "t"), "-L/usr/lib/i386-linux-gnu"] + \
          ["-l:" + l for l in libs]
    rc, out = run(cmd)
    return rc == 0, out.strip().splitlines()[-1] if out.strip() else ""


def check_pc(r):
    print("PC build (tools/build_port.sh: gcc -m32, SDL2 + OpenGL; EGL/GBM for headless runs and the voice pack)")
    if BASE == "macos":
        r.add("pc", "32-bit x86 toolchain", False, "macOS cannot build -m32 x86; use Linux or WSL2 for the PC build",
              None)
        return
    if BASE == "windows":
        r.add("pc", "Linux shell", False, "run this from WSL2 (Ubuntu): the build is a Linux build",
              "wsl --install -d Ubuntu")
        return
    with tempfile.TemporaryDirectory() as tmp:
        for cc, ext, key, label in (("gcc", "c", "gcc32", "gcc -m32 (C, 32-bit libc)"),
                                    ("g++", "cpp", "g++32", "g++ -m32 (C++, 32-bit libstdc++)")):
            if not shutil.which(cc):
                r.add("pc", label, False, f"{cc} not found", pkg_hint(key))
                continue
            ok, why = link_test(tmp, cc, ext, [])
            r.add("pc", label, ok, "" if ok else why[:70], pkg_hint(key))
        sdl_h = os.path.exists("/usr/include/SDL2/SDL.h")
        r.add("pc", "SDL2 headers (/usr/include/SDL2)", sdl_h, "", pkg_hint("sdl2-dev"))
        if shutil.which("gcc"):
            for lib, key, grp, what in (("libSDL2-2.0.so.0", "sdl2-32", "pc", "window + input"),
                                        ("libGL.so.1", "gl-32", "pc", "OpenGL"),
                                        ("libEGL.so.1", "egl-32", "release", "headless GL (voice pack, ground-detail masks, gates)"),
                                        ("libgbm.so.1", "gbm-32", "release", "headless GL device"),
                                        ("libOSMesa.so.8", "osmesa-32", "optional", "software GL, GFX=osmesa")):
                ok, why = link_test(tmp, "gcc", "c", [lib])
                r.add(grp, f"i386 {lib}", ok, what if ok else what + ": not linkable", pkg_hint(key))


def check_3ds(r):
    print("3DS build (Makefile.3ds: devkitPro devkitARM + libctru; citro3d is vendored in lib/citro3d)")
    dkp = os.environ.get("DEVKITPRO", "/opt/devkitpro")
    dka = os.environ.get("DEVKITARM", os.path.join(dkp, "devkitARM"))
    dkp_fix = {
        "debian": "devkitPro pacman: https://devkitpro.org/wiki/devkitPro_pacman (Debian/Ubuntu: "
                  "wget https://apt.devkitpro.org/install-devkitpro-pacman && chmod +x install-devkitpro-pacman && "
                  "sudo ./install-devkitpro-pacman), then: sudo dkp-pacman -S --needed 3ds-dev",
        "macos": "devkitPro pacman installer .pkg: https://github.com/devkitPro/pacman/releases, then: "
                 "sudo dkp-pacman -S --needed 3ds-dev",
        "arch": "add the devkitPro repositories (https://devkitpro.org/wiki/devkitPro_pacman), then: "
                "sudo pacman -S --needed 3ds-dev",
    }.get(BASE, "devkitPro pacman: https://devkitpro.org/wiki/devkitPro_pacman, then: sudo dkp-pacman -S --needed 3ds-dev")
    pac = "sudo pacman -S --needed" if BASE == "arch" else "sudo dkp-pacman -S --needed"
    r.add("3ds", "devkitPro ($DEVKITPRO)", os.path.isdir(dkp), dkp, dkp_fix)
    gcc = os.path.join(dka, "bin", "arm-none-eabi-gcc")
    if os.path.exists(gcc):
        rc, out = run([gcc, "-dumpversion"])
        r.add("3ds", "devkitARM arm-none-eabi-gcc", rc == 0, out.strip(), f"{pac} devkitARM")
    else:
        r.add("3ds", "devkitARM arm-none-eabi-gcc", False, gcc, f"{pac} devkitARM")
    ctru = os.path.join(dkp, "libctru", "lib", "libctru.a")
    r.add("3ds", "libctru", os.path.exists(ctru), "", f"{pac} libctru")
    tools = os.path.join(dkp, "tools", "bin")
    for t, pkg, grp in (("picasso", "picasso", "3ds"), ("bin2s", "general-tools", "3ds"),
                        ("3dsxtool", "3dstools", "3ds"), ("tex3ds", "tex3ds", "packs")):
        p = os.path.join(tools, t)
        r.add(grp, f"{t}", os.path.exists(p), p if os.path.exists(p) else "", f"{pac} {pkg}")
    if shutil.which("tex3ds") is None and os.path.exists(os.path.join(tools, "tex3ds")):
        print(f"           note: {tools} is not on PATH; the build scripts find it there anyway "
              f"(or: source /etc/profile.d/devkit-env.sh)")
    libs = [os.path.join(dkp, "portlibs", "3ds", "lib", l)
            for l in ("libcurl.a", "libmbedtls.a", "libmbedx509.a", "libmbedcrypto.a")]
    have = all(os.path.exists(l) for l in libs)
    r.add("release", "3ds-curl + 3ds-mbedtls (updater)", have,
          "the self-updater is compiled in" if have else "without them the .3dsx builds with no updater; "
          "`make release` refuses", f"{pac} 3ds-curl 3ds-mbedtls")


def check_packs(r):
    print("asset packs (voice pack, new models, baked N64 textures, HD textures, ground-detail masks, water: tools/build.sh)")
    for mod, key in (("numpy", "numpy"), ("PIL", "pillow")):
        rc, out = run([sys.executable, "-I", "-c", f"import {mod}; print({mod}.__version__)"])
        r.add("packs", f"python3 module {mod}", rc == 0, out.strip() if rc == 0 else "the packs are skipped",
              pkg_hint(key))
    # the new models only: Blender runs without a display; pip fetches numpy, scipy, scikit-image and Pillow for its own Python
    b = shutil.which(os.environ.get("BLENDER", "blender"))
    rc, out = run([b, "--version"]) if b else (127, "")
    r.add("optional", "Blender (the new models)", rc == 0,
          out.strip().splitlines()[0] if rc == 0 and out.strip() else "without it the game has the original models", pkg_hint("blender"))
    rc, out = run([sys.executable, "-m", "pip", "--version"])
    r.add("optional", "python3 pip (the new models)", rc == 0, "" if rc == 0 else "Blender's packages cannot be fetched", pkg_hint("pip"))


def check_cia(r):
    print("CIA packaging (make -f Makefile.3ds release)")
    d = os.path.join(ROOT, "tools", "3ds-cia")
    for t in ("makerom", "bannertool"):
        p = os.path.join(d, t)
        ok = os.path.isfile(p) and os.access(p, os.X_OK)
        r.add("release", f"tools/3ds-cia/{t}", ok, "" if ok else "not in devkitPro",
              "python3 tools/setup.py --get-cia-tools" if BASE in ("debian", "fedora", "arch", "linux")
              else "see tools/3ds-cia/README.md")
    for t in ("convert", "identify"):
        r.add("release", f"ImageMagick {t}", shutil.which(t) is not None, "", pkg_hint("imagemagick"))
    ico = os.path.join(ROOT, "turok.ico")
    r.add("optional", "turok.ico (HOME menu icon art)", os.path.exists(ico),
          "" if os.path.exists(ico) else "a plain placeholder icon is generated instead", None)


def check_rom(r):
    print("game data (you supply it: this project does not provide or link to a ROM)")
    if not os.path.exists(ROM):
        r.add("rom", "baserom.us.v12.z64", False, "not in the checkout root",
              "copy your own dump of the US v1.2 cartridge to ./baserom.us.v12.z64 "
              "(python3 tools/setup.py --fix-rom <your dump> converts .v64/.n64 byte order)")
        return
    data = open(ROM, "rb").read()
    magic = struct.unpack(">I", data[:4])[0] if len(data) >= 4 else 0
    if magic != 0x80371240:
        r.add("rom", "baserom.us.v12.z64 byte order", False, f"first word 0x{magic:08X}, not a .z64",
              "python3 tools/setup.py --fix-rom baserom.us.v12.z64")
        return
    code, ver = data[0x3B:0x3F].decode("ascii", "replace"), data[0x3F]
    crc = struct.unpack(">II", data[0x10:0x18])
    sha1 = hashlib.sha1(data).hexdigest()
    if sha1 == ROM_SHA1:
        r.add("rom", "baserom.us.v12.z64", True, f"US v1.2 ({code}, v{ver}), SHA-1 {sha1[:12]}... matches")
    elif code == "NTUE" and len(data) == ROM_SIZE and crc == ROM_HDR_CRC:
        r.add("rom", "baserom.us.v12.z64", True,
              f"header is US v1.2 but SHA-1 {sha1[:12]}... differs from the tested dump (may still work)")
    else:
        r.add("rom", "baserom.us.v12.z64", False,
              f"code {code} v{ver}, {len(data)} bytes, CRC32 {zlib.crc32(data):08x}: not the US v1.2 cartridge",
              "this port needs Turok: Dinosaur Hunter (USA) v1.2 (game code NTUE, version 2)")


def check_hd(r):
    print("HD texture pack (optional, third party: tools/hd/fetch_iddqd.sh)")
    rc, out = run([os.path.join(ROOT, "tools", "hd", "fetch_iddqd.sh"), "--print-path"])
    path = out.strip().splitlines()[-1] if rc == 0 and out.strip() else ""
    detail = {0: path, 2: "not downloaded: N64 textures only (see tools/hd/fetch_iddqd.sh --help)",
              3: "found, but not the expected file (wrong SHA-256)"}.get(rc, out.strip()[-70:])
    r.add("optional", "iDDQD pack (iddqd.zip)", rc == 0, detail,
          "tools/hd/fetch_iddqd.sh (prints the ModDB steps)" if rc != 0 else None)


# --------------------------------------------------------------------------------------------------------------
def sha256_file(p):
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def get_cia_tools():
    if not (sys.platform.startswith("linux") and platform.machine() in ("x86_64", "AMD64")):
        print("--get-cia-tools fetches the Linux x86_64 builds; for other systems see tools/3ds-cia/README.md")
        return 1
    d = os.path.join(ROOT, "tools", "3ds-cia")
    os.makedirs(d, exist_ok=True)
    for name, (url, want) in CIA_TOOLS.items():
        dst = os.path.join(d, name)
        if os.path.isfile(dst) and os.access(dst, os.X_OK):
            print(f"[cia-tools] {name}: already present")
            continue
        print(f"[cia-tools] {name}: {url}")
        with tempfile.TemporaryDirectory() as tmp:
            arc = os.path.join(tmp, os.path.basename(url))
            urllib.request.urlretrieve(url, arc)
            got = sha256_file(arc)
            if got != want:
                print(f"[cia-tools] {name}: SHA-256 {got} != expected {want}; not installed")
                return 1
            if arc.endswith(".zip"):
                with zipfile.ZipFile(arc) as z:
                    data = z.read(name)
            else:
                with tarfile.open(arc) as t:
                    m = next(m for m in t.getmembers() if os.path.basename(m.name) == name and m.isfile())
                    data = t.extractfile(m).read()
            with open(dst, "wb") as f:
                f.write(data)
            os.chmod(dst, 0o755)
            print(f"[cia-tools] {name}: installed {dst}")
    return 0


def fix_rom(src):
    data = open(src, "rb").read()
    magic = struct.unpack(">I", data[:4])[0]
    if magic == 0x80371240:
        out = data
    elif magic == 0x37804012:           # .v64: 16-bit byte-swapped
        b = bytearray(data)
        b[0::2], b[1::2] = data[1::2], data[0::2]
        out = bytes(b)
    elif magic == 0x40123780:           # .n64: 32-bit little-endian words
        b = bytearray(data)
        for i in range(4):
            b[i::4] = data[3 - i::4]
        out = bytes(b)
    else:
        print(f"[rom] {src}: not an N64 ROM image (first word 0x{magic:08X})")
        return 1
    if out[0x3B:0x3F] != b"NTUE":
        print(f"[rom] {src}: game code {out[0x3B:0x3F]!r}, this port needs the US release (NTUE)")
        return 1
    if os.path.abspath(src) != ROM or out is not data:
        with open(ROM + ".part", "wb") as f:
            f.write(out)
        os.replace(ROM + ".part", ROM)
        print(f"[rom] wrote {ROM} (.z64 byte order)")
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0],
                                 formatter_class=argparse.RawDescriptionHelpFormatter, epilog=__doc__)
    ap.add_argument("--for", dest="target", choices=sorted(NEEDS), default="default",
                    help="the build to check for strictly (default: PC + 3DS .3dsx, what tools/build.sh makes)")
    ap.add_argument("--get-cia-tools", action="store_true")
    ap.add_argument("--fix-rom", metavar="FILE")
    a = ap.parse_args()

    if a.get_cia_tools and get_cia_tools():
        return 1
    if a.fix_rom and fix_rom(a.fix_rom):
        return 1

    print(f"Turok port setup check ({FAM}, {platform.machine()}), checkout {ROOT}\n")
    r = Report()
    check_core(r)
    check_pc(r)
    check_3ds(r)
    check_packs(r)
    check_cia(r)
    check_rom(r)
    check_hd(r)

    groups = NEEDS[a.target]
    fixes, seen = [], set()
    for g, name, ok, detail, fix in r.rows:
        if not ok and fix and fix not in seen:
            seen.add(fix)
            fixes.append((g, name, fix))
    print()
    if fixes:
        if BASE == "debian" and any("apt install" in f for _, _, f in fixes) and any(":i386" in f for _, _, f in fixes):
            print("The i386 packages need the i386 architecture enabled once:\n"
                  "    sudo dpkg --add-architecture i386 && sudo apt update\n")
        print("To fix (required for --for %s are marked *):" % a.target)
        for g, name, fix in fixes:
            star = "*" if (g in groups or g == "core") else " "
            print(f"  {star} {name}:\n        {fix}")
        print()
    bad = r.missing(groups)
    if bad:
        print(f"NOT READY for '{a.target}': {len(bad)} required item(s) missing (marked * above).")
        return 1
    print(f"READY for '{a.target}'." + (" Next: tools/build.sh  (the CIA: --for release, then tools/build.sh release)"
                                        if a.target == "default" else ""))
    return 0


if __name__ == "__main__":
    sys.exit(main())
