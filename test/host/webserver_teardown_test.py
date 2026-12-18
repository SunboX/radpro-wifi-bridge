# SPDX-FileCopyrightText: 2026 André Fiedler
# SPDX-License-Identifier: GPL-3.0-or-later

"""Exercise the actual original/patched Arduino WebServer destructor."""
import argparse
import os
from pathlib import Path
import runpy
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--cxx", default="c++")
parser.add_argument("--sdk")
args = parser.parse_args()
packages = Path(os.environ.get("PLATFORMIO_CORE_DIR", Path.home() / ".platformio")) / "packages"
framework = Path(os.environ.get("RADPRO_ARDUINO_FRAMEWORK_DIR", packages / "framework-arduinoespressif32"))
source = framework / "libraries/WebServer/src/WebServer.cpp"
parsing_source = framework / "libraries/WebServer/src/Parsing.cpp"
original = source.read_text()
parsing = parsing_source.read_text()
cmake = shutil.which("cmake") or str(packages / "tool-cmake/bin/cmake")

# Stand-ins for the members the destructor touches. RequestArgument counts its live instances,
# so the harness sees every element of an argument array that is never deleted.
harness = r'''
#include <cassert>
#define WEBSERVER_DIGEST_AUTH 0
struct RequestArgument {
    static inline int live = 0;
    RequestArgument() { ++live; }
    ~RequestArgument() { --live; }
    RequestArgument *next = nullptr;
};
struct RequestHandler {
    RequestHandler *following = nullptr;
    RequestHandler *next() { return following; }
};
struct MiddlewareChain {};
struct Listener { void close() {} };
struct WebServer {
    ~WebServer();
    void _clearRequestHeaders() {}
    void _clearResponseHeaders() {}
    Listener _server;
    MiddlewareChain *_chain = nullptr;
    RequestHandler *_firstHandler = nullptr;
    int _currentArgCount = 0;
    RequestArgument *_currentArgs = nullptr;
    int _postArgsLen = 0;
    RequestArgument *_postArgs = nullptr;
};
DESTRUCTOR
int main() {
    {
        WebServer idle; // never parsed a request: both arrays are null
    }
    assert(RequestArgument::live == 0);
    {
        // State after a POST form with one field, as Parsing.cpp leaves it: the form fields in
        // _postArgs (always WEBSERVER_MAX_POST_ARGS = 32 slots) and a copy in _currentArgs.
        WebServer server;
        server._postArgs = new RequestArgument[32];
        server._postArgsLen = 1;
        server._currentArgs = new RequestArgument[1];
        server._currentArgCount = 1;
    }
#if ORIGINAL
    // Neither array is freed, so both outlive the server.
    assert(RequestArgument::live == 33);
#else
    assert(RequestArgument::live == 0);
    {
        // A GET with two query arguments: Parsing.cpp allocates count + 1 slots.
        WebServer server;
        server._currentArgs = new RequestArgument[3];
        server._currentArgCount = 2;
    }
    assert(RequestArgument::live == 0);
#endif
}
'''


def destructor(text):
    """Return the WebServer destructor definition from a WebServer.cpp text.

    Args:
        text: Complete contents of an original or patched WebServer.cpp.

    Returns:
        The definition from ``WebServer::~WebServer() {`` through its closing brace at column 0.

    Raises:
        ValueError: If the destructor is missing or not closed by a ``}`` line.
    """
    start = text.index("WebServer::~WebServer() {")
    return text[start:text.index("\n}\n", start) + 3]


with tempfile.TemporaryDirectory(prefix="radpro-webserver-") as temporary:
    work = Path(temporary)
    fixture = work / "libraries/WebServer/src/WebServer.cpp"
    parsing_fixture = fixture.parent / "Parsing.cpp"
    fixture.parent.mkdir(parents=True)
    fixture.write_text(original)
    parsing_fixture.write_text(parsing)
    (work / "CMakeLists.txt").write_text(f'''cmake_minimum_required(VERSION 3.16)
project(webserver_patch LANGUAGES CXX)
add_library(arduino_under_test STATIC "{fixture}")
function(idf_component_get_property output component property)
 set(${{output}} arduino_under_test PARENT_SCOPE)
endfunction()
include("{ROOT / 'cmake/arduino_webserver.cmake'}")
get_target_property(selected arduino_under_test SOURCES)
file(WRITE "${{CMAKE_BINARY_DIR}}/selected.txt" "${{selected}}")
''')
    command = [cmake, "-S", str(work), "-B", str(work / "build")]
    subprocess.run(command, check=True, capture_output=True, text=True)
    patched_file = work / "build/framework-patches/WebServer.cpp"
    assert (work / "build/selected.txt").read_text() == str(patched_file)
    patched = patched_file.read_text()
    # Only the destructor changes.
    assert patched.replace(destructor(patched), "") == original.replace(destructor(original), "")
    for label, text in (("original", original), ("patched", patched)):
        cpp = work / f"{label}.cpp"
        cpp.write_text(harness.replace("DESTRUCTOR", destructor(text)))
        binary = work / label
        compile_command = [args.cxx, "-std=c++17", f"-DORIGINAL={int(label == 'original')}"]
        if args.sdk:
            compile_command += ["-isysroot", args.sdk]
        subprocess.run(compile_command + [str(cpp), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)

    class Env:
        """Minimal SCons/PlatformIO construction environment for tools/arduino_framework_patches.py."""

        def PioPlatform(self):
            """Return this object as the PlatformIO platform."""
            return self

        def get_package_dir(self, package):
            """Return the framework directory under test for any package name."""
            return str(framework)

        def subst(self, value):
            """Expand any construction variable to the temporary build directory."""
            return str(work / "build")

        def File(self, path):
            """Return the path itself instead of an SCons file node."""
            return Path(path)

        def AddBuildMiddleware(self, callback, pattern):
            """Record each registered pattern and keep the callback so the test can call it directly."""
            self.patterns = getattr(self, "patterns", []) + [pattern]
            self.callback = callback

    class Node:
        """Minimal SCons source node wrapping a file path."""

        def __init__(self, path):
            """Store the source path."""
            self.path = path

        def srcnode(self):
            """Return this node as its own source node."""
            return self

        def get_abspath(self):
            """Return the wrapped path as a string."""
            return str(self.path)

    env = Env()
    runpy.run_path(str(ROOT / "tools/arduino_framework_patches.py"),
                   init_globals={"env": env, "Import": lambda name: None})
    assert "*WebServer.cpp" in env.patterns
    assert env.callback(env, Node(source)) == patched_file
    for unrelated in (Node(work / "other/WebServer.cpp"), Node(parsing_source)):
        assert env.callback(env, unrelated) is unrelated
    patched_file.unlink()
    try:
        env.callback(env, Node(source))
        raise AssertionError("Missing patched source was silently accepted")
    except RuntimeError:
        pass

    # A future framework change must stop the build until this patch is reviewed: a different
    # destructor, a destructor that already frees the arrays, or arrays no longer owned via new[].
    for target, before, after in (
            (fixture, "  _clearRequestHeaders();\n", "  _clearArguments();\n  _clearRequestHeaders();\n"),
            (fixture, "  delete _chain;\n", "  delete _chain;\n  delete[] _currentArgs;\n"),
            (parsing_fixture, "_currentArgs = new (std::nothrow) RequestArgument[_currentArgCount + 1]",
             "_currentArgs = _argumentPool.take(_currentArgCount + 1)"),
            (parsing_fixture, "_postArgs = new (std::nothrow) RequestArgument[WEBSERVER_MAX_POST_ARGS]",
             "_postArgs = _argumentPool.take(WEBSERVER_MAX_POST_ARGS)")):
        content = original if target == fixture else parsing
        assert before in content, before
        fixture.write_text(original)
        parsing_fixture.write_text(parsing)
        target.write_text(content.replace(before, after, 1))
        rejected = subprocess.run(command, capture_output=True, text=True)
        assert rejected.returncode and "review the compatibility patch" in rejected.stderr, after
    assert source.read_text() == original and parsing_source.read_text() == parsing
print("Arduino WebServer patch frees the argument arrays of the last request")
