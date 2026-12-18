# SPDX-FileCopyrightText: 2026 André Fiedler
# SPDX-License-Identifier: GPL-3.0-or-later

"""Check that tools/wifimanager_warnings.py relaxes only format errors and only for WiFiManager."""
import argparse
import fnmatch
from pathlib import Path
import runpy

ROOT = Path(__file__).resolve().parents[2]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--cxx")  # Passed by the test runner; nothing is compiled here.
parser.add_argument("--sdk")
parser.parse_args()


class Env:
    """Minimal SCons/PlatformIO construction environment that records flags and middleware."""

    def __init__(self):
        """Start with the flag that ESP-IDF 5 adds to every compilation."""
        self.flags = ["-Werror=all"]

    def AddBuildMiddleware(self, callback, pattern):
        """Keep the registered middleware and its path pattern."""
        self.callback = callback
        self.pattern = pattern

    def AppendUnique(self, CCFLAGS):
        """Append compiler flags that are not present yet."""
        self.flags += [flag for flag in CCFLAGS if flag not in self.flags]


project, library = Env(), Env()
runpy.run_path(str(ROOT / "tools/wifimanager_warnings.py"), init_globals={"env": project, "Import": lambda name: None})
node = object()
assert project.callback(library, node) is node
project.callback(library, node)
assert library.flags == ["-Werror=all", "-Wno-error=format"]  # After -Werror=all, and only once.
assert project.flags == ["-Werror=all"]
assert fnmatch.fnmatch(".pio/libdeps/board/WiFiManager/WiFiManager.cpp", project.pattern)
assert not fnmatch.fnmatch("lib/AppSupport/ConfigPortal/WiFiPortalService.cpp", project.pattern)
print("Only WiFiManager is compiled with format mismatches as warnings")
