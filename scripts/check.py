"""Read-only validation of this source snapshot. Run with python3 -IB."""
import ast
import hashlib
import json
from pathlib import Path, PurePosixPath
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from sources import lock

def require(condition, what):
    if not condition:
        raise ValueError(what)

def examine(paths):
    seen = set()
    for name, data in paths.items():
        key = PurePosixPath(name)
        require(not key.is_absolute() and ".." not in key.parts and key.as_posix() == name
                and re.fullmatch(r"[A-Za-z0-9_./-]+", name), "unsafe path " + name)
        require(name.lower() not in seen, "case collision " + name)
        seen.add(name.lower())
        require(key.suffix in {".py",".sh",".json",".c",".h",".inc",".md",".ld",".patch",".dts",".config"}
                or name in {".gitattributes",".gitignore","linux/exports","SHA256SUMS","LICENSE","LICENSES/MIT.txt"}, "unexpected file " + name)
        require(b"\x00" not in data and b"\r" not in data and 0 < len(data) < 200000, "invalid text " + name)
        text = data.decode("utf8")
        probe = text
        if name == "userspace/usb.sh":
            # Fixed, locally administered gadget examples only.
            for n in (1,2):
                mac = ":".join(["02","18","03","00","00",f"{n:02}"])
                require(probe.count(mac) == 1, "unexpected NCM template")
                probe = probe.replace(mac, "")
        patterns = [
            r"-----BEG" + r"IN [A-Z0-9 ]*PRIVATE KEY-----", r"openssh-key-" + "v1",
            r"ssh-(?:ed25519|rsa)\s+AAAA[A-Za-z0-9+/]{20,}",
            r"(?:gh[pousr]_|github_pat_)[A-Za-z0-9_]{20,}",
            r"(?:[a-z]:[/\\]users[/\\]|/ho" + r"me/[^/\s]+/|/Us" + r"ers/[^/\s]+/)",
            r"(?<![0-9A-Za-z_])[0-9]{15}(?![0-9A-Za-z_])",
            r"(?<![\da-f])(?:[\da-f]{2}:){5}[\da-f]{2}(?![\da-f])",
        ]
        for index, pattern in enumerate(patterns):
            require(not re.search(pattern, probe, re.I), f"possible private data in {name} (check {index})")
        if key.suffix == ".py":
            ast.parse(text, filename=name)
        if key.suffix == ".json":
            json.loads(text)
        if key.suffix == ".md":
            for ref in re.findall(r"\]\(([^)]+)\)", text):
                if ref.startswith(("https://", "#")):
                    continue
                link = (ROOT / key.parent / ref.split("#")[0]).resolve()
                require(link.is_relative_to(ROOT) and link.relative_to(ROOT).as_posix() in paths,
                        "missing link " + ref)

def main():
    files = {}
    for path in ROOT.rglob("*"):
        item = path.relative_to(ROOT)
        if item.parts[0] == ".git":
            continue
        require(not path.is_symlink() and path.resolve().is_relative_to(ROOT), "symlink " + str(item))
        if path.is_dir():
            continue
        require(path.is_file() and path.stat().st_size < 200000, "unexpected " + str(item))
        files[item.as_posix()] = path.read_bytes()
    examine(files)
    checks = "".join(hashlib.sha256(data).hexdigest() + "  " + name + "\n"
                     for name, data in sorted(files.items()) if name != "SHA256SUMS")
    require(checks.encode() == files["SHA256SUMS"], "snapshot changed. Compare against SHA256SUMS")
    for name, flags in {
        "linux/n10.config": ["# CONFIG_MMU is not set", "CONFIG_NZ_R5_LAB=y",
                             "CONFIG_BINFMT_FLAT=y", "CONFIG_CFG80211_REQUIRE_SIGNED_REGDB=y",
                             "CONFIG_CFG80211_USE_KERNEL_REGDB_KEYS=y"],
        "linux/lbf1a-n10.dts": ["lbf,n10-io2;", "arm,cortex-r5", "0x02000000"],
        "userspace/dropbear.options.h": ["DROPBEAR_SVR_PASSWORD_AUTH 0", "DROPBEAR_ED25519 1"],
        "userspace/rootfs.py": ["nz-placeholder-", "shake_256", "authorized_keys"],
    }.items():
        require(all(term.encode() in files[name] for term in flags), "configuration " + name)
    require(len(lock()) == 17 and "hostapd" in lock(), "source lock")
    require(b"Version 2, June 1991" in files["LICENSE"], "GPLv2 license")
    require(b"Permission is hereby granted" in files["LICENSES/MIT.txt"], "MIT license")
    require(b"GPL-2.0-only" in files["LICENSING.md"] and b"MIT" in files["LICENSING.md"], "license map")
    print(f"PASS {len(files)} files, {len(lock())} input pins, hashes, text, relative links, configuration and privacy checks")

if __name__ == "__main__":
    main()
