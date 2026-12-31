#!/usr/bin/env python3
"""Build an unpaired Linux + initramfs and SDIO modules from pinned local sources."""
import argparse
import ctypes as ct
import io
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tarfile

ROOT = Path(__file__).resolve().parent
sys.path.insert(0, str(ROOT / "scripts"))
from sources import digest, inputs


def zstd_data(path):
    # These nine locked component archives are small. No Python package required.
    lib = ct.CDLL("libzstd.so.1")
    lib.ZSTD_decompress.argtypes = [ct.c_void_p, ct.c_size_t, ct.c_void_p, ct.c_size_t]
    lib.ZSTD_decompress.restype = ct.c_size_t
    data = path.read_bytes()
    buf = ct.create_string_buffer(32 << 20)
    size = lib.ZSTD_decompress(buf, len(buf), data, len(data))
    if size > len(buf):
        raise ValueError(f"zstd failed for {path.name}")
    return io.BytesIO(buf[:size])


def extract(path, dest, take):
    """Only stage regular files under one release directory. Ignore all links."""
    buf = zstd_data(path) if path.suffix == ".zst" else None
    with tarfile.open(name=str(path) if buf is None else None, fileobj=buf, mode="r:*") as archive:
        for m in archive:
            if not m.isfile():
                continue
            name = m.name.partition("/")[2]
            if not name or not take(name):
                continue
            p = dest / name
            if p.is_absolute() and p.resolve().is_relative_to(dest) and not p.exists():
                p.parent.mkdir(parents=True, exist_ok=True)
                with p.open("xb") as out, archive.extractfile(m) as inp:
                    shutil.copyfileobj(inp, out)
            else:
                raise ValueError(f"Invalid archive path {m.name}")


def prepare(dst, archives):
    for d in ("apps-work", "apps-src/sources", "ssh-src", "ssh-out", "owrt/obj",
              "owrt/kbuild", "owrt/out", "owrt-lean/src", "wifi/src", "out"):
        (dst / d).mkdir(parents=True, exist_ok=True)
    for src, path in (("toolchain", "apps-src/src"), ("userspace", "owrt/src"),
                      ("userspace/lean", "owrt-lean/src"), ("linux/wifi", "wifi/src"),
                      ("linux", "owrt/src"), ("linux/modules", "modules")):
        for p in sorted((ROOT / src).iterdir()):
            if p.is_file():
                text = p.read_text().replace("/work/v54", str(dst))
                (dst / path).mkdir(exist_ok=True)
                (dst / path / p.name).write_text(text)
    shutil.copyfile(ROOT / "userspace/usb-bridge.c", dst / "ssh-src/init.c")
    shutil.copyfile(ROOT / "userspace/dropbear.options.h", dst / "ssh-out/dropbear.options.h")
    shutil.copyfile(ROOT / "scripts/compile.sh", dst / "compile.sh")
    app = dst / "apps-src/sources"
    checks = []
    for key, path in archives.items():
        if key in ("busybox", "dropbear", "uClibc-ng"):
            shutil.copyfile(path, app / path.name)
            checks.append(digest(path) + "  " + path.name + "\n")
        elif key == "hostapd":
            shutil.copyfile(path, dst / "wifi" / "hostapd.tar.zst")
        elif key == "openwrt":
            extract(path, dst / "owrt/release", lambda s: s.startswith((
                "package/base-files/files/", "package/system/procd/files/",
                "package/system/uci/files/", "package/network/config/netifd/files/")))
        elif key == "linux":
            subprocess.run(["tar", "-xJf", path, "--no-same-owner", "-C", dst / "owrt"], check=True)
        elif key == "driver":
            extract(path, dst / "wifi/vendor", lambda s: re.fullmatch(
                r"aic8800_(fdrv|bsp)/[A-Za-z0-9_-]+\.[ch]", s) and "firmware_array.c" not in s)
        elif key == "regdb":
            extract(path, dst / "wifi/regdb", lambda s: s in ("regulatory.db", "regulatory.db.p7s"))
        else:
            extract(path, dst / "owrt/upstream" / key, lambda s: not s.startswith(("tests/", ".git")))
    (app / "SHA256SUMS").write_text("".join(checks))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archives", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--compare", action="store_true", help="Fail on any difference from the reference build")
    args = parser.parse_args()
    dst, cache = args.output.resolve(), args.archives.resolve()
    if sys.platform != "linux" or os.getuid() == 0 or not __debug__:
        parser.error("Use an unprivileged Linux account with Python assertions enabled")
    if (dst.exists() or dst.is_relative_to(ROOT) or dst.is_relative_to(cache)
            or not re.fullmatch(r"/[A-Za-z0-9_./-]+", str(dst))):
        parser.error("Choose a new directory outside the repository and archive cache, with a simple ASCII path")
    archives = inputs(cache)
    dst.mkdir()
    prepare(dst, archives)
    env = dict(PATH=os.environ["PATH"], LC_ALL="C", TZ="UTC", HOME=str(dst / "apps-work"),
               NZ_BUILD_ONLY="1", NZ_LTO="1", NZ_THUMB="1", NZ_MULTICALL="1", PYTHONDONTWRITEBYTECODE="1")
    subprocess.run(["bash", "compile.sh"], cwd=dst, env=env, check=True)
    expected = json.loads((ROOT / "reference.json").read_bytes())
    report = {}
    for name, ref in expected.items():
        p = dst / "out" / name
        actual = digest(p)
        report[name] = dict(sha256=actual, bytes=p.stat().st_size, match=actual == ref)
        print("MATCH" if actual == ref else "DIFF", name, actual)
    (dst / "result.json").write_text(json.dumps(report, indent=2, sort_keys=True) + "\n")
    if args.compare and not all(r["match"] for r in report.values()):
        raise SystemExit("Rebuild differs. Compare result.json against reference.json.")


if __name__ == "__main__":
    main()
