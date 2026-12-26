"""Builds every folder in plugins/ into dist/, the files of one GitHub release."""
import hashlib
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).parent
DIST = ROOT / "dist"


def version(folder):
    """Grows with every commit that touches the plugin: Sunbird updates only to a higher version."""
    commits = subprocess.check_output(
        ["git", "rev-list", "--count", "HEAD", "--", str(folder.relative_to(ROOT)), "build.py"],
        cwd=ROOT, text=True,
    ).strip()
    return f"1.2.{commits}"


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def build(folder, release_url):
    name = folder.name
    meta = json.loads((folder / "plugin.json").read_text("utf-8"))
    code = (folder / "index.js").read_text("utf-8")
    native = folder / "native.c"
    if native.exists():
        dll = DIST / f"{name}.dll"
        subprocess.run(
            ["x86_64-w64-mingw32-gcc", "-O2", "-Wall", "-Wextra", "-shared", "-static-libgcc", "-s",
             "-Wl,--no-insert-timestamp", "-o", str(dll), str(native)],
            check=True,
        )
        code = code.replace("__DLL_URL__", f"{release_url}/{dll.name}")
        code = code.replace("__DLL_SHA256__", sha256(dll))

    number = version(folder)
    header = [
        f"// @description {meta['description']}",
        f"// @version {number}",
        "// @author TapochekQwq",
    ]
    if "platform" in meta:
        header.append(f"// @platform {meta['platform']}")
    if meta.get("permissions"):
        header.append(f"// @permissions {' '.join(meta['permissions'])}")
    script = DIST / f"{name}.js"
    script.write_text("\n".join(header) + '\n"use strict";\n' + code, "utf-8", newline="\n")

    entry = {"name": name, "version": number, "description": meta["description"],
             "format": "js", "url": script.name, "sha256": sha256(script)}
    if "platform" in meta:
        entry["platform"] = meta["platform"]
    return entry


def main():
    tag = sys.argv[1]
    repo = os.environ.get("GITHUB_REPOSITORY", "TapochekQwq/sunbird-plugins")
    release_url = f"https://github.com/{repo}/releases/download/{tag}"
    shutil.rmtree(DIST, ignore_errors=True)
    DIST.mkdir()
    index = [build(folder, release_url)
             for folder in sorted((ROOT / "plugins").iterdir()) if folder.is_dir()]
    (DIST / "external.json").write_text(json.dumps(index, indent=2, ensure_ascii=False) + "\n", "utf-8")


if __name__ == "__main__":
    main()
