# SPDX-FileCopyrightText: 2026 André Fiedler
# SPDX-License-Identifier: GPL-3.0-or-later

"""Use the CMake-patched framework sources for PlatformIO's separate Arduino libraries too."""

from pathlib import Path

Import("env")  # Provided by PlatformIO

framework = Path(env.PioPlatform().get_package_dir("framework-arduinoespressif32"))

# Framework source -> the cmake/ script that writes its patched copy to $BUILD_DIR/framework-patches/.
patched_sources = {
    (framework / "libraries/Network/src/NetworkManager.cpp").resolve(): "cmake/arduino_dns.cmake",
    (framework / "libraries/WebServer/src/WebServer.cpp").resolve(): "cmake/arduino_webserver.cmake",
}


def use_patched_source(build_env, node):
    """Swap a patched framework source for the copy its cmake/ script generated.

    PlatformIO compiles the Network and WebServer libraries a second time as separate Arduino
    libraries, outside the ESP-IDF CMake build, so the patched copies CMake writes to
    ``$BUILD_DIR/framework-patches/`` must be substituted through build middleware as well.

    Args:
        build_env: PlatformIO SCons construction environment of the library being built.
        node: SCons file node of the source about to be compiled.

    Returns:
        The original node for every other source, otherwise a file node for the patched copy.

    Raises:
        RuntimeError: If the patched copy was not generated, so an unpatched build never slips through.
    """
    source = Path(node.srcnode().get_abspath()).resolve()
    script = patched_sources.get(source)
    if script is None:
        return node
    patched = Path(build_env.subst("$BUILD_DIR")) / "framework-patches" / source.name
    if not patched.is_file():
        raise RuntimeError(script + " did not generate the patched copy of " + source.name)
    return build_env.File(str(patched))


for patched_source in patched_sources:
    env.AddBuildMiddleware(use_patched_source, "*" + patched_source.name)
