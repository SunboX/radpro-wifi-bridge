# SPDX-FileCopyrightText: 2026 André Fiedler
# SPDX-License-Identifier: GPL-3.0-or-later

"""Exercise the actual original/patched Arduino DNS entry point."""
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
source = framework / "libraries/Network/src/NetworkManager.cpp"
original = source.read_text()
cmake = shutil.which("cmake") or str(packages / "tool-cmake/bin/cmake")

harness = r'''
#include <cassert>
#include <cstdint>
#include <cstring>
#define CONFIG_LWIP_IPV6 0
#define log_d(...) ((void)0)
#define log_e(...) ((void)0)
struct IPAddress {
    uint32_t value = 0;
    IPAddress() = default;
    IPAddress(uint32_t v) : value(v) {}
    bool fromString(const char *s) { if (s && std::strcmp(s,"192.0.2.1")==0) {value=42;return true;}return false; }
    IPAddress &operator=(uint32_t v) {value=v;return *this;}
    operator uint32_t() const {return value;}
};
using err_t = int;
constexpr int ERR_OK=0, EAI_FAIL=202, SOCK_STREAM=1, AF_UNSPEC=0, AF_INET6=10, ESP_NETIF_ID_MAX=1;
struct sockaddr { int family; };
struct sockaddr_in { int family; struct { uint32_t s_addr; } sin_addr; };
struct addrinfo { int ai_family, ai_socktype; sockaddr *ai_addr; };
using Network_Interface_ID = int;
struct NetworkInterface { bool hasGlobalIPv6() {return false;} bool hasIP() {return true;} };
NetworkInterface *getNetifByID(Network_Interface_ID) { static NetworkInterface station; return &station; }
bool hasGlobalV6=false, hasGlobalV4=true;
void dns_clear_cache() {}
int blockingCalls=0, resolverCalls=0;
// lwIP reports a failed lookup with a positive EAI_* code.
int lwip_getaddrinfo(const char *name,const char*,const addrinfo*,addrinfo **result) {
    ++blockingCalls;
    static sockaddr_in address{2,{123}};
    static addrinfo info{2,SOCK_STREAM,reinterpret_cast<sockaddr *>(&address)};
    if (std::strcmp(name,"success.example")!=0) {return EAI_FAIL;}
    *result=&info;
    return ERR_OK;
}
void lwip_freeaddrinfo(addrinfo *) {}
extern "C" int radpro_resolve_hostname(const char *name,uint32_t *address) {
    ++resolverCalls;*address=std::strcmp(name,"success.example")==0 ? 123 : 0;return *address!=0;
}
struct NetworkManager { int hostByName(const char*,IPAddress&); };
METHOD
int main() {
    NetworkManager network;IPAddress address;
    assert(network.hostByName("192.0.2.1",address)==1 && uint32_t(address)==42);
    assert(blockingCalls==0 && resolverCalls==0);
    assert(network.hostByName("success.example",address)==1 && uint32_t(address)==123);
#if ORIGINAL
    // The lookup blocks the calling task, and a failure is a non-zero code. The framework's own
    // callers test `!hostByName(...)`, so they take the failure for success.
    assert(blockingCalls==1 && resolverCalls==0);
    assert(network.hostByName("missing.example",address)!=0 && uint32_t(address)==0);
#else
    assert(blockingCalls==0 && resolverCalls==1);
    assert(network.hostByName("missing.example",address)==0 && uint32_t(address)==0);
    assert(network.hostByName(nullptr,address)==0 && uint32_t(address)==0);
    assert(network.hostByName("",address)==0 && resolverCalls==2);
#endif
}
'''

with tempfile.TemporaryDirectory(prefix="radpro-dns-") as temporary:
    work = Path(temporary)
    fixture = work / "libraries/Network/src/NetworkManager.cpp"
    fixture.parent.mkdir(parents=True)
    fixture.write_text(original)
    (work / "CMakeLists.txt").write_text(f'''cmake_minimum_required(VERSION 3.16)
project(dns_patch LANGUAGES CXX)
add_library(arduino_under_test STATIC "{fixture}")
function(idf_component_get_property output component property)
 set(${{output}} arduino_under_test PARENT_SCOPE)
endfunction()
include("{ROOT / 'cmake/arduino_dns.cmake'}")
get_target_property(selected arduino_under_test SOURCES)
file(WRITE "${{CMAKE_BINARY_DIR}}/selected.txt" "${{selected}}")
''')
    command = [cmake, "-S", str(work), "-B", str(work / "build")]
    subprocess.run(command, check=True, capture_output=True, text=True)
    patched_file = work / "build/framework-patches/NetworkManager.cpp"
    assert (work / "build/selected.txt").read_text() == str(patched_file)
    patched = patched_file.read_text()
    assert "lwip_getaddrinfo(" not in patched
    for label, text in (("original", original), ("patched", patched)):
        start = text.index("int NetworkManager::hostByName(")
        method = text[start:text.index("uint8_t *NetworkManager::macAddress(uint8_t *mac)")]
        cpp = work / f"{label}.cpp"
        cpp.write_text(harness.replace("METHOD", method))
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
            """Keep the registered middleware so the test can call it directly; the pattern is ignored."""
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
    assert env.callback(env, Node(source)) == patched_file
    unrelated = Node(work / "other/NetworkManager.cpp")
    assert env.callback(env, unrelated) is unrelated
    patched_file.unlink()
    try:
        env.callback(env, Node(source))
        raise AssertionError("Missing patched source was silently accepted")
    except RuntimeError:
        pass

    # A future framework change must stop the build until this patch is reviewed.
    for before, after in (("err = lwip_getaddrinfo(aHostname, servname, &hints, &res);", "err = resolve(aHostname);"),
                          ("  return err;\n}", "  return 0;\n}"),
                          ("int NetworkManager::hostByName(const char *aHostname, IPAddress &aResult) {", "int NetworkManager::lookup() {")):
        assert before in original
        fixture.write_text(original.replace(before, after))
        rejected = subprocess.run(command, capture_output=True, text=True)
        assert rejected.returncode and "review the compatibility patch" in rejected.stderr, before
    assert source.read_text() == original
print("Arduino DNS patch replaces the blocking lookup and reports failures as 0")
