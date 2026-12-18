# SPDX-FileCopyrightText: 2026 André Fiedler
# SPDX-License-Identifier: GPL-3.0-or-later

"""Check the request-header limits of the pinned WebServer library with the bridge's build flag.

Arduino-ESP32 2.0.17 read headers without a length or total time limit, which the bridge patched at
build time. Arduino-ESP32 3.3.12 limits both. The test runs the installed readLineWithLimit() with
WEBSERVER_MAX_HEADER_WAIT from platformio.ini on a fake clock.
"""

import argparse
import os
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--cxx", default="c++")
parser.add_argument("--sdk")
args = parser.parse_args()
packages = Path(os.environ.get("PLATFORMIO_CORE_DIR", Path.home() / ".platformio")) / "packages"
framework = Path(os.environ.get("RADPRO_ARDUINO_FRAMEWORK_DIR", packages / "framework-arduinoespressif32"))
library = framework / "libraries/WebServer/src"
source = (library / "Parsing.cpp").read_text()
header = (library / "WebServer.h").read_text()
# The status enum and the reader are the code under test; _parseRequest() follows them.
reader = source[source.index("enum class LineStatus {"):source.index("bool WebServer::_parseRequest(NetworkClient &client) {")]
# The request line and all headers share one deadline in each of the three places that read them.
assert source.count("readLineWithLimit(client, req, WEBSERVER_MAX_LINE_LEN, headerPhaseStart, WEBSERVER_MAX_HEADER_WAIT)") == 3


def limit(name):
    """Return the default of one numeric WebServer.h limit.

    Args:
        name: Macro name, for example ``WEBSERVER_MAX_LINE_LEN``.

    Returns:
        The default value as an integer.

    Raises:
        AssertionError: If WebServer.h no longer defines the macro as a number.
    """
    match = re.search(rf"#define {name}\s+(\d+)", header)
    assert match, name
    return int(match.group(1))


budget = re.search(r"-DWEBSERVER_MAX_HEADER_WAIT=(\d+)", (ROOT / "platformio.ini").read_text())
assert budget and int(budget.group(1)) == 3000
assert "#ifndef WEBSERVER_MAX_HEADER_WAIT" in header  # The build flag must be able to override the default.

harness = r'''
#include <cassert>
#include <string>
#define log_e(...) ((void)0)
static unsigned long now = 0;
static unsigned long millis() { return now; }
static void yield() { ++now; }
struct String : std::string {
    String &operator=(const char *text) { assign(text); return *this; }
};
// Releases one byte every `interval` ms of the fake clock.
struct NetworkClient {
    std::string data;
    unsigned long interval = 0, start = now;
    size_t pos = 0;
    unsigned long getTimeout() const { return 5000; } // WebServer uses HTTP_MAX_SEND_WAIT.
    int peek() const { return pos == data.size() || now - start < pos * interval ? -1 : static_cast<unsigned char>(data[pos]); }
    int read() { const int value = peek(); pos += value >= 0; return value; }
};
READER
int main() {
    String line;
    NetworkClient normal{"POST /backup/restore HTTP/1.1\r\nContent-Length: 4\r\n\r\nBODY"};
    const unsigned long phase = now;
    assert(readLineWithLimit(normal, line, MAX_LINE, phase, BUDGET) == LineStatus::Ok && line == "POST /backup/restore HTTP/1.1");
    assert(readLineWithLimit(normal, line, MAX_LINE, phase, BUDGET) == LineStatus::Ok && line == "Content-Length: 4");
    assert(readLineWithLimit(normal, line, MAX_LINE, phase, BUDGET) == LineStatus::Ok && line.empty());
    assert(normal.data.substr(normal.pos) == "BODY"); // The limits never consume the upload body.

    // One byte every 350 ms never hits the idle timeout, only the shared deadline.
    now = 0;
    NetworkClient slow{"X-Slow: " + std::string(40, 'a') + "\r\n", 350};
    assert(readLineWithLimit(slow, line, MAX_LINE, 0, BUDGET) == LineStatus::TimedOut);
    assert(now == BUDGET && slow.pos < slow.data.size());

    // Complete short lines do not restart the deadline.
    now = 0;
    NetworkClient drip{"a\r\nb\r\nc\r\nd\r\ne\r\nf\r\n", 350};
    unsigned lines = 0;
    while (readLineWithLimit(drip, line, MAX_LINE, 0, BUDGET) == LineStatus::Ok) { ++lines; }
    assert(lines > 0 && lines < 6 && now == BUDGET);

    now = 0;
    NetworkClient huge{std::string(MAX_LINE + 20, 'a')};
    assert(readLineWithLimit(huge, line, MAX_LINE, 0, BUDGET) == LineStatus::TooLong);
    assert(line.size() == MAX_LINE);

    now = 0;
    NetworkClient unfinished{"unfinished"};
    assert(readLineWithLimit(unfinished, line, MAX_LINE, 0, BUDGET) == LineStatus::TimedOut && now == BUDGET);
}
'''

with tempfile.TemporaryDirectory(prefix="radpro-web-header-") as temporary:
    cpp = Path(temporary) / "headers.cpp"
    binary = Path(temporary) / "headers"
    cpp.write_text(harness.replace("READER", reader))
    command = [args.cxx, "-std=c++17", f"-DMAX_LINE={limit('WEBSERVER_MAX_LINE_LEN')}", f"-DBUDGET={budget.group(1)}",
               f"-DWEBSERVER_MAX_LINE_WAIT={limit('WEBSERVER_MAX_LINE_WAIT')}"]
    if args.sdk:
        command += ["-isysroot", args.sdk]
    subprocess.run(command + [str(cpp), "-o", str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
print("Pinned WebServer ends slow, endless and unfinished request headers within the configured limits")
