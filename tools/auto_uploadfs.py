# SPDX-FileCopyrightText: 2026 André Fiedler
#
# SPDX-License-Identifier: GPL-3.0-or-later

"""
Ensures the LittleFS image is rebuilt and uploaded whenever the normal
firmware upload runs.
"""

Import("env")

import subprocess
import sys
from pathlib import Path

from fs_partition import resolve_fs_partition


def build_littlefs_image(env, fs_size):
    """Build ``$BUILD_DIR/littlefs.bin`` from the project's ``data/`` directory with mklittlefs.

    Uses a 4096-byte block size and 256-byte page size, matching the ESP32 flash geometry
    expected by the Arduino LittleFS driver.

    Args:
        env: PlatformIO SCons construction environment.
        fs_size: Filesystem partition size in bytes; the image is created with exactly this size.

    Returns:
        Path to the generated image.

    Raises:
        RuntimeError: If the tool-mklittlefs package is not installed.
        subprocess.CalledProcessError: If mklittlefs fails.
    """
    project_dir = Path(env["PROJECT_DIR"])
    build_dir = Path(env.subst("$BUILD_DIR"))
    image_path = build_dir / "littlefs.bin"
    build_dir.mkdir(parents=True, exist_ok=True)

    packages_dir = Path(env.subst("$PROJECT_PACKAGES_DIR"))
    tool_path = packages_dir / "tool-mklittlefs" / "mklittlefs"
    if not tool_path.exists():
        raise RuntimeError(f"LittleFS tool not found at {tool_path}")

    print(f"[auto_uploadfs] Building LittleFS image ({fs_size:#x} bytes)…")
    subprocess.check_call(
        [
            str(tool_path),
            "-b",
            "4096",
            "-p",
            "256",
            "-c",
            str(project_dir / "data"),
            "-s",
            str(fs_size),
            str(image_path),
        ]
    )
    return image_path


def upload_filesystem(source, target, env):
    """PlatformIO post-upload action that rebuilds and flashes the LittleFS image with esptool.

    Does nothing when the partition table has no filesystem partition. Only the ``esptool``
    upload protocol is supported; other protocols are skipped with a message. Blocks until
    esptool finishes.

    Args:
        source: SCons source nodes of the upload target (unused).
        target: SCons target nodes of the upload target (unused).
        env: PlatformIO SCons construction environment.

    Returns:
        None.

    Raises:
        RuntimeError: If no upload port or esptool package can be found.
        subprocess.CalledProcessError: If building or flashing the image fails.
    """
    fs_partition = resolve_fs_partition(env)
    if not fs_partition:
        return

    image_path = build_littlefs_image(env, fs_partition["size"])

    upload_protocol = env.subst("$UPLOAD_PROTOCOL")
    if upload_protocol != "esptool":
        print(
            f"[auto_uploadfs] Upload protocol '{upload_protocol}' not supported for automatic LittleFS upload."
        )
        return

    upload_port = env.subst("$UPLOAD_PORT").strip('"') or env.AutodetectUploadPort()
    if not upload_port:
        raise RuntimeError("[auto_uploadfs] Unable to determine upload port for LittleFS image")

    # Platform 8.x ships esptool 5 as a standalone executable in tool-esptool. Its
    # command and option names use dashes instead of underscores.
    esptool_dir = env.PioPlatform().get_package_dir("tool-esptool")
    if not esptool_dir:
        raise RuntimeError("Unable to locate the tool-esptool package")
    esptool_path = Path(esptool_dir) / ("esptool.exe" if sys.platform == "win32" else "esptool")

    board_config = env.BoardConfig()
    before_reset = board_config.get("upload.before_reset", "default-reset")
    after_reset = board_config.get("upload.after_reset", "hard-reset")
    chip = board_config.get("build.mcu", "esp32")
    flash_mode = env.subst("${__get_board_flash_mode(__env__)}").strip('"')
    flash_freq = env.subst("${__get_board_f_image(__env__)}").strip('"')
    upload_speed = (env.subst("$UPLOAD_SPEED") or "921600").strip('"')

    cmd = [
        str(esptool_path),
        "--chip",
        chip,
        "--port",
        upload_port,
        "--baud",
        upload_speed,
        "--before",
        before_reset,
        "--after",
        after_reset,
        "write-flash",
        "-z",
        "--flash-mode",
        flash_mode,
        "--flash-freq",
        flash_freq,
        "--flash-size",
        "detect",
        hex(fs_partition["offset"]),
        str(image_path),
    ]

    print(
        f"[auto_uploadfs] Uploading LittleFS image to 0x{fs_partition['offset']:06x} via {upload_port}…"
    )
    subprocess.check_call(cmd)


env.AddPostAction("upload", upload_filesystem)
