# SPDX-FileCopyrightText: 2026 André Fiedler
# SPDX-License-Identifier: GPL-3.0-or-later

"""Use CMake-patched sources for PlatformIO's separate networking libraries too."""

from pathlib import Path

Import("env")  # Provided by PlatformIO

framework_source = Path(env.PioPlatform().get_package_dir("framework-arduinoespressif32")) / "libraries/WiFi/src/WiFiClient.cpp"
http_parser_source = framework_source.parents[3] / "libraries/WebServer/src/Parsing.cpp"
dns_source = framework_source.with_name("WiFiGeneric.cpp")


def use_patched_wifi_client(build_env, node):
    """Swap a framework networking source for the copy patched by the CMake framework patches.

    PlatformIO compiles WiFiClient.cpp, WiFiGeneric.cpp and WebServer's Parsing.cpp as part of
    separate Arduino libraries, so the patched copies CMake writes to
    ``$BUILD_DIR/framework-patches/`` must be substituted through build middleware.

    Args:
        build_env: PlatformIO SCons construction environment of the library being built.
        node: SCons file node of the source about to be compiled.

    Returns:
        The original node for unrelated sources, otherwise a file node for the patched copy.

    Raises:
        RuntimeError: If the patched copy was not generated, so an unpatched build never slips through.
    """
    source = Path(node.srcnode().get_abspath()).resolve()
    if source not in (framework_source.resolve(), http_parser_source.resolve(), dns_source.resolve()):
        return node
    patched = Path(build_env.subst("$BUILD_DIR")) / "framework-patches" / source.name
    if not patched.is_file():
        raise RuntimeError("CMake did not generate the networking compatibility patch for " + source.name)
    return build_env.File(str(patched))


env.AddBuildMiddleware(use_patched_wifi_client, "*WiFiClient.cpp")
env.AddBuildMiddleware(use_patched_wifi_client, "*WiFiGeneric.cpp")
env.AddBuildMiddleware(use_patched_wifi_client, "*WebServer/src/Parsing.cpp")
