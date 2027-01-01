#!/usr/bin/env python3
# License: GPLv3
"""Build a self-contained portable Windows 11 kitty bundle in dist/kitty-windows/."""

import os
import re
import shutil
import struct
import subprocess
import sys
import sysconfig
from collections import deque
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DIST = ROOT / 'dist' / 'kitty-windows'
UCRT_BIN = Path(sys.executable).resolve().parent
UCRT_ROOT = UCRT_BIN.parent

DLL_RE = re.compile(r'DLL Name:\s*(\S+)', re.IGNORECASE)


def find_dll_deps(binary: Path) -> list[str]:
    cp = subprocess.run(['objdump', '-p', str(binary)], capture_output=True, text=True, check=False)
    if cp.returncode != 0:
        return []
    return DLL_RE.findall(cp.stdout)


def write_png_as_ico(png_paths: list[Path], ico_path: Path) -> None:
    """Wrap one or more PNG images in a standard Windows Vista+ ICO container."""
    images: list[tuple[int, int, bytes]] = []
    for p in png_paths:
        if not p.is_file():
            continue
        png = p.read_bytes()
        # Read width/height from PNG IHDR chunk (bytes 16..24)
        w, h = struct.unpack('>II', png[16:24])
        images.append((0 if w >= 256 else w, 0 if h >= 256 else h, png))
    if not images:
        return
    header = struct.pack('<HHH', 0, 1, len(images))  # reserved=0, type=1 (ICO), count=N
    offset = 6 + 16 * len(images)
    entries = bytearray()
    payload = bytearray()
    for bw, bh, png in images:
        entries.extend(struct.pack('<BBBBHHII', bw, bh, 0, 0, 1, 32, len(png), offset))
        payload.extend(png)
        offset += len(png)
    ico_path.write_bytes(header + entries + payload)


def copy_tree_filtered(src: Path, dst: Path, ignore_fn=None) -> None:
    if dst.exists():
        shutil.rmtree(dst)
    shutil.copytree(src, dst, ignore=ignore_fn)


def main() -> None:
    if DIST.exists():
        shutil.rmtree(DIST)
    DIST.mkdir(parents=True, exist_ok=True)

    launcher = ROOT / 'kitty' / 'launcher' / 'kitty.exe'
    if not launcher.is_file():
        raise SystemExit(f'Missing {launcher}; run `mise run build` first.')
    shutil.copy2(launcher, DIST / 'kitty.exe')
    kitten = ROOT / 'kitty' / 'launcher' / 'kitten.exe'
    if kitten.is_file():
        shutil.copy2(kitten, DIST / 'kitten.exe')
    for extra_bin in ('conpty.dll', 'OpenConsole.exe', 'kitty-wsl-bridge'):
        src_bin = ROOT / 'kitty' / 'launcher' / extra_bin
        if src_bin.is_file():
            shutil.copy2(src_bin, DIST / extra_bin)

    # Copy kitty Python package + compiled .pyd extensions
    def ignore_kitty(directory: str, names: list[str]) -> set[str]:
        ignored: set[str] = set()
        rel = Path(directory).relative_to(ROOT / 'kitty')
        for n in names:
            if n in ('__pycache__', 'launcher'):
                ignored.add(n)
            elif n.endswith(('.c', '.h', '.m', '.cpp', '.o', '.d', '.pyi')):
                ignored.add(n)
            elif rel == Path('.') and n.endswith('.pyd') and n not in ('fast_data_types.pyd', 'glfw-win32.pyd', 'vulkan.pyd'):
                ignored.add(n)
        return ignored

    copy_tree_filtered(ROOT / 'kitty', DIST / 'kitty', ignore_kitty)
    copy_tree_filtered(ROOT / 'kittens', DIST / 'kittens', shutil.ignore_patterns('__pycache__', '*.go', '*.c', '*.h'))
    for asset in ('shaders', 'fonts', 'logo', 'shell-integration'):
        src = ROOT / asset
        if src.is_dir():
            copy_tree_filtered(src, DIST / asset, shutil.ignore_patterns('__pycache__'))

    # Generate Windows .ico for shortcuts and installer
    logo_pngs = [p for p in (ROOT / 'logo' / 'kitty.png', ROOT / 'logo' / 'kitty-128.png') if p.is_file()]
    if logo_pngs:
        write_png_as_ico(logo_pngs, DIST / 'kitty.ico')

    # Copy Python standard library (trimmed of tests/GUI bloat)
    pyver = f'python{sys.version_info.major}.{sys.version_info.minor}'
    stdlib_src = Path(sysconfig.get_paths()['stdlib'])
    stdlib_dst = DIST / 'lib' / pyver
    stdlib_dst.parent.mkdir(parents=True, exist_ok=True)
    copy_tree_filtered(
        stdlib_src,
        stdlib_dst,
        shutil.ignore_patterns('__pycache__', 'test', 'tests', 'idlelib', 'tkinter', 'turtledemo', 'ensurepip', 'venv', 'lib2to3'),
    )

    # Collect transitive MSYS2 UCRT64 DLLs (DirectWrite is native Windows, no libfontconfig needed)
    seeds = [
        DIST / 'kitty.exe',
        DIST / 'kitty' / 'fast_data_types.pyd',
        DIST / 'kitty' / 'glfw-win32.pyd',
        DIST / 'kitty' / 'vulkan.pyd',
    ]
    dynload = stdlib_dst / 'lib-dynload'
    if dynload.is_dir():
        seeds.extend(dynload.glob('*.pyd'))

    seen: set[str] = set()
    queue: deque[Path] = deque(p for p in seeds if p.is_file())
    copied_dlls = 0

    while queue:
        cur = queue.popleft()
        for dll in find_dll_deps(cur):
            key = dll.lower()
            if key in seen:
                continue
            seen.add(key)
            cand = UCRT_BIN / dll
            if cand.is_file():
                dst = DIST / cand.name
                shutil.copy2(cand, dst)
                copied_dlls += 1
                queue.append(cand)

    total_mb = sum(p.stat().st_size for p in DIST.rglob('*') if p.is_file()) / (1024 * 1024)
    print(f'Portable Windows bundle created at: {DIST}')
    print(f'  Copied {copied_dlls} runtime DLLs, total size: {total_mb:.1f} MB')


if __name__ == '__main__':
    main()
