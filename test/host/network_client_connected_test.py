# SPDX-FileCopyrightText: 2026 André Fiedler
# SPDX-License-Identifier: GPL-3.0-or-later

"""Check that the pinned NetworkClient::connected() ignores a stale errno.

Arduino-ESP32 2.0.17 evaluated errno after a successful recv() and dropped healthy sockets, which
the bridge patched at build time. Arduino-ESP32 3.x fixed this. The test runs the installed
framework method, so a framework change that brings the fault back fails here.
"""

import argparse
import os
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--cxx", default="c++")
parser.add_argument("--sdk")
args = parser.parse_args()
packages = Path(os.environ.get("PLATFORMIO_CORE_DIR", Path.home() / ".platformio")) / "packages"
framework = Path(os.environ.get("RADPRO_ARDUINO_FRAMEWORK_DIR", packages / "framework-arduinoespressif32"))
text = (framework / "libraries/Network/src/NetworkClient.cpp").read_text()
method = text[text.index("uint8_t NetworkClient::connected()"):text.index("IPAddress NetworkClient::remoteIP(int fd)")]

harness = r'''
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#define MSG_PEEK 1
#define MSG_DONTWAIT 8
#define log_d(...) ((void)0)
#define log_i(...) ((void)0)
static int result = 0, error = 0, calls = 0;
static int recv(int fd, void *, size_t size, int flags) {
    // The probe must not block and must leave received data in the socket.
    if (fd != 54 || size != 1 || flags != (MSG_DONTWAIT | MSG_PEEK)) { std::puts("unexpected probe"); return -1; }
    ++calls;
    if (result < 0) errno = error;
    return result;
}
class NetworkClient {
    bool _connected = true;
public:
    int fd() { return 54; }
    void stop() { _connected = false; }
    uint8_t connected();
};
METHOD
int main() {
    // Successful probes must ignore an error left by a different socket.
    for (int received : {0, 1}) {
        for (int stale : {0, ECONNRESET, ENOTCONN, EPIPE, ECONNREFUSED, ECONNABORTED}) {
            NetworkClient client; result = received; errno = stale;
            if (!client.connected()) { std::puts("stale errno disconnected healthy socket"); return 1; }
        }
    }
    // Real failures from this probe must still disconnect the socket.
    for (int fatal : {ECONNRESET, ENOTCONN, EPIPE, ECONNREFUSED, ECONNABORTED}) {
        NetworkClient client; result = -1; error = fatal; errno = 0;
        if (client.connected()) return 2;
        int previous = calls;
        if (client.connected() || calls != previous) return 3;
    }
    for (int retryable : {EWOULDBLOCK, ENOENT}) {
        NetworkClient client; result = -1; error = retryable; errno = ECONNRESET;
        if (!client.connected()) return 4;
    }
    return 0;
}
'''

with tempfile.TemporaryDirectory(prefix="radpro-network-client-") as temporary:
    source = Path(temporary) / "connected.cpp"
    binary = Path(temporary) / "connected"
    source.write_text(harness.replace("METHOD", method))
    command = [args.cxx, "-std=c++17"]
    if args.sdk:
        command += ["-isysroot", args.sdk]
    subprocess.run(command + [str(source), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
print("Pinned NetworkClient::connected() keeps healthy sockets and reports real errors")
