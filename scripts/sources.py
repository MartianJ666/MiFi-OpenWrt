"""Fetch public build inputs explicitly or verify a pre-populated directory offline."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import tempfile
import urllib.request

ROOT = Path(__file__).resolve().parents[1]


def digest(p):
    with p.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def lock():
    data = json.loads((ROOT / "sources.lock.json").read_bytes())
    names = set()
    for key, item in data.items():
        name = item["file"]
        if not re.fullmatch(r"[A-Za-z0-9_+~-][A-Za-z0-9._+~-]*", name) or name in names:
            raise ValueError(f"Invalid input name for {key}")
        if not re.fullmatch(r"[0-9a-f]{64}", item["sha256"]):
            raise ValueError(f"Invalid checksum for {key}")
        if not item["urls"] or any(not u.startswith("https://") for u in item["urls"]):
            raise ValueError(f"Expected HTTPS for {key}")
        names.add(name)
    return data


def fetch(path, item):
    errors = []
    for url in item["urls"]:
        try:
            with tempfile.TemporaryDirectory(dir=path.parent) as tmp:
                part = Path(tmp) / "source"
                with urllib.request.urlopen(url, timeout=120) as response, part.open("xb") as f:
                    if not response.geturl().startswith("https://"):
                        raise ValueError("Insecure redirect")
                    shutil.copyfileobj(response, f)
                if digest(part) != item["sha256"]:
                    raise ValueError("SHA-256 mismatch")
                if path.exists() or path.is_symlink():
                    raise ValueError("Destination changed")
                part.rename(path)
                return
        except (OSError, ValueError) as exc:
            errors.append(f"{url} -> {exc}")
    raise RuntimeError("\n".join(errors))


def inputs(directory, download=False):
    if directory.is_relative_to(ROOT):
        raise ValueError("Keep the archive cache outside the source tree")
    if download:
        directory.mkdir(parents=True, exist_ok=True)
    result = {}
    for key, item in lock().items():
        path = directory / item["file"]
        if path.is_symlink():
            raise ValueError(f"Unexpected symlink {path}")
        if download and not path.exists():
            print("Fetching", path.name, flush=True)
            fetch(path, item)
        if not path.is_file() or digest(path) != item["sha256"]:
            raise ValueError(f"Missing or modified archive {path}")
        result[key] = path
    print("Verified", len(result), "source archives", flush=True)
    return result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--fetch", action="store_true", help="Download missing archives over HTTPS")
    args = parser.parse_args()
    inputs(args.directory.resolve(), args.fetch)
