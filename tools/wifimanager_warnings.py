# SPDX-FileCopyrightText: 2026 André Fiedler
# SPDX-License-Identifier: GPL-3.0-or-later

"""Keep printf format mismatches in WiFiManager as warnings instead of build errors."""

Import("env")  # Provided by PlatformIO


def relax_format_errors(build_env, node):
    """Add ``-Wno-error=format`` to the environment that compiles WiFiManager.

    ESP-IDF 5 builds with ``-Werror=all``, and its toolchain defines ``uint32_t`` as
    ``unsigned long``. WiFiManager 2.0.17 prints such values with ``%d``. Both types have 32 bits on
    the ESP32-S3, so the output is correct. The flag must follow ``-Werror=all`` to take effect,
    which ``build_flags`` cannot do. The bridge's own code keeps treating format mismatches as errors.

    PlatformIO gives every library its own environment, so the change stays inside WiFiManager.
    The source node is returned unchanged because the platform's later middleware expects one.

    Args:
        build_env: PlatformIO SCons construction environment of the WiFiManager library; modified.
        node: SCons file node of the source about to be compiled.

    Returns:
        The unchanged source node.
    """
    build_env.AppendUnique(CCFLAGS=["-Wno-error=format"])
    return node


env.AddBuildMiddleware(relax_format_errors, "*WiFiManager/WiFiManager.cpp")
