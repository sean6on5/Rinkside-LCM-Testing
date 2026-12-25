#!/usr/bin/env python3
"""Package Legacy Classic for Linux: one Setup file (an AppImage) that carries the
launcher, the installer and our game build. Runs on Windows or Linux.

    python tools/release/package_lcm_linux.py --windows-setup <LegacyClassic-Setup-X.exe>
        --linux-bin <launcher/target/linux> [--out out/release-lcm]

The game is the same Windows program as in the Windows release (Proton or wine runs it), so
the game build, ffmpeg, the archive unpacker and the version come out of that release's
Setup, which package_lcm.ps1 made. Only the launcher, the installer, the Setup around them
and the README are Linux's own (launcher/build-linux.sh, or CI's launcher-programs-linux).

No game files, nothing published: it only writes LegacyClassic-Setup-<version>.AppImage.
"""
import argparse
import pathlib
import re
import shutil
import sys
import zipfile

# Proton and wine bring their own Visual C++ runtime; theirs is the one tested.
WINDOWS_ONLY = re.compile(r"(LegacyClassic\.exe|nhl-legacy-builder\.exe|README\.txt|payload/(msvcp|vcruntime)140\w*\.dll)", re.I)
NEEDED = ["payload/manifest.toml", "payload/nhllegacy.exe", "payload/rexruntime.dll", "payload/amd_fidelityfx_vk.dll",
          "payload/ffmpeg.exe", "payload/tunables_schema.tsv", "payload/extractor/fightnight.bms",
          "payload/extractor/quickbms.exe", "payload/extractor/extract_big_cli.exe", "THIRD-PARTY-NOTICES.txt"]


def program(folder: pathlib.Path, name: str, appimage: bool) -> pathlib.Path:
    path = folder / name
    if not path.is_file():
        sys.exit(f"missing: {path}")
    with path.open("rb") as f:
        head = f.read(11)
    if head[:4] != b"\x7fELF" or (appimage and head[8:11] != b"AI\x02"):
        sys.exit(f"{path} is not {'an AppImage' if appimage else 'a Linux program'}: build it with launcher/build-linux.sh")
    return path


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--windows-setup", type=pathlib.Path, required=True)
    p.add_argument("--linux-bin", type=pathlib.Path, required=True)
    p.add_argument("--out", type=pathlib.Path, default=pathlib.Path("out/release-lcm"))
    a = p.parse_args()

    launcher = program(a.linux_bin, "rinkside", True)
    setup = program(a.linux_bin, "rinkside-setup", True)
    builder = program(a.linux_bin, "nhl-legacy-builder", False)
    if not zipfile.is_zipfile(a.windows_setup):
        sys.exit(f"{a.windows_setup} carries no release: use the packaged LegacyClassic-Setup-<version>.exe")

    with zipfile.ZipFile(a.windows_setup) as release:
        names = set(release.namelist())
        if missing := [n for n in NEEDED if n not in names]:
            sys.exit(f"{a.windows_setup} lacks {', '.join(missing)}")
        version = re.search(r'^version\s*=\s*"(\d+\.\d+\.\d+)"', release.read("payload/manifest.toml").decode(), re.M)
        if not version:
            sys.exit("no version in the release's payload/manifest.toml")

        a.out.mkdir(parents=True, exist_ok=True)
        out = a.out / f"LegacyClassic-Setup-{version[1]}.AppImage"
        part = out.with_name(out.name + ".part")
        shutil.copyfile(setup, part)
        # Setup finds the zip on the end of its own file (launcher/setup/src/install.rs).
        with zipfile.ZipFile(part, "a", zipfile.ZIP_DEFLATED) as z:
            def add(name: str, source, mode: int) -> None:
                info = zipfile.ZipInfo(name, (2020, 1, 1, 0, 0, 0))
                info.compress_type = zipfile.ZIP_DEFLATED
                info.create_system = 3  # Unix: the mode below counts
                info.external_attr = (0o100000 | mode) << 16
                with source as src, z.open(info, "w", force_zip64=True) as to:
                    shutil.copyfileobj(src, to, 1 << 20)

            add("legacy-classic", launcher.open("rb"), 0o755)
            add("nhl-legacy-builder", builder.open("rb"), 0o755)
            add("README.txt", (pathlib.Path(__file__).parent / "README.lcm-linux.txt").open("rb"), 0o644)
            for item in release.infolist():
                if not item.is_dir() and not WINDOWS_ONLY.fullmatch(item.filename):
                    add(item.filename, release.open(item), 0o644)
    part.chmod(0o755)
    part.replace(out)
    print(f"Packaged {out} ({out.stat().st_size / 1e6:.0f} MB)")


if __name__ == "__main__":
    main()
