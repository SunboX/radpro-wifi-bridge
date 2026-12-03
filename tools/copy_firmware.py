# SPDX-FileCopyrightText: 2026 André Fiedler
#
# SPDX-License-Identifier: GPL-3.0-or-later

"""
PlatformIO post-build helper that copies generated binaries into the
GitHub Pages bundle consumed by ESP Web Tools.

The script runs after each successful build and updates
`docs/web-install/firmware/latest/` with the current bootloader, partition table,
and application image so the web installer always serves the latest
artifacts.
"""

import shutil
from pathlib import Path

from fs_partition import resolve_fs_partition

Import("env")  # Provided by PlatformIO


def _copy_with_log(src: Path, dest: Path) -> None:
    """Copy a file while emitting a short status line.

    The PlatformIO output then shows which artifacts were refreshed. Parent directories of
    ``dest`` are created as needed and file metadata is preserved.

    Args:
        src: Existing source file.
        dest: Destination file; overwritten if it exists.

    Returns:
        None.
    """
    dest.parent.mkdir(parents=True, exist_ok=True)
    shutil.copy2(src, dest)
    print(f"[copy_firmware] Copied {src} -> {dest}")


def copy_firmware_bundle(source, target, env) -> None:
    """Copy bootloader, partition table and application image into the web installer bundle.

    Post-action callback invoked by PlatformIO after the main firmware image is produced. The
    files land in ``docs/web-install/firmware/latest/``; missing artifacts are reported as
    warnings instead of failing the build.

    Args:
        source: SCons source nodes of the firmware target (unused).
        target: SCons target nodes of the firmware target (unused).
        env: PlatformIO SCons construction environment.

    Returns:
        None.
    """
    project_dir = Path(env["PROJECT_DIR"])
    build_dir = Path(env.subst("$BUILD_DIR"))
    dest_dir = project_dir / "docs" / "web-install" / "firmware" / "latest"

    progname = env.subst("$PROGNAME") or "firmware"

    mapping = {
        "bootloader.bin": "bootloader.bin",
        "partitions.bin": "partitions.bin",
        f"{progname}.bin": "radpro-wifi-bridge.bin",
    }

    missing = []
    for src_name, dest_name in mapping.items():
        src_path = build_dir / src_name
        if not src_path.exists():
            missing.append(src_path)
            continue
        dest_path = dest_dir / dest_name
        _copy_with_log(src_path, dest_path)

    if missing:
        for path in missing:
            print(f"[copy_firmware] WARNING: expected artifact missing: {path}")
        print("[copy_firmware] Web installer bundle is incomplete; run a full PlatformIO build.")


# Register callback after the primary firmware image is built.
env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", copy_firmware_bundle)


def copy_filesystem_bundle(source, target, env) -> None:
    """Copy ``littlefs.bin`` into the web installer bundle after it was built.

    Skips the copy with a warning when the image or the filesystem partition is missing.

    Args:
        source: SCons source nodes of the filesystem target (unused).
        target: SCons target nodes of the filesystem target (unused).
        env: PlatformIO SCons construction environment.

    Returns:
        None.

    Raises:
        RuntimeError: If the image is larger than the filesystem partition (sizes in bytes).
    """
    project_dir = Path(env["PROJECT_DIR"])
    build_dir = Path(env.subst("$BUILD_DIR"))
    dest_dir = project_dir / "docs" / "web-install" / "firmware" / "latest"

    fs_image = build_dir / "littlefs.bin"
    if not fs_image.exists():
        print(f"[copy_firmware] WARNING: filesystem image missing: {fs_image}")
        return

    fs_partition = resolve_fs_partition(env)
    if not fs_partition:
        print("[copy_firmware] WARNING: filesystem partition not found; skipping copy.")
        return

    image_size = fs_image.stat().st_size
    if image_size > fs_partition["size"]:
        raise RuntimeError(
            f"[copy_firmware] Filesystem image {image_size} bytes exceeds partition size {fs_partition['size']} bytes"
        )

    dest_path = dest_dir / "littlefs.bin"
    _copy_with_log(fs_image, dest_path)


# Mirror filesystem image alongside firmware bundle when available.
env.AddPostAction("$BUILD_DIR/littlefs.bin", copy_filesystem_bundle)
