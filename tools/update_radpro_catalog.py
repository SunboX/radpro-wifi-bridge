# SPDX-FileCopyrightText: 2026 André Fiedler
# SPDX-License-Identifier: GPL-3.0-or-later
"""Regenerate the pinned Rad Pro image catalog in FirmwareCatalog.h.

The bridge only flashes detector images whose exact size and SHA-256 are compiled
into lib/AppSupport/RadProUpdate/FirmwareCatalog.h. This tool downloads every image
of the supported build environments (the `models[]` table in UpdatePolicy.h) from
the upstream Gissio/radpro-installer repository at one commit, hashes it, and
rewrites the block between the BEGIN/END GENERATED CATALOG markers.

Pin a commit, not a branch: the bridge serves the download links from that commit
so they keep working after upstream publishes the next release.

Usage:
    python3 tools/update_radpro_catalog.py --commit <radpro-installer commit SHA>

Review the upstream installer diff and release notes before committing a new
catalog: the bridge's flash procedure must still match the upstream one.
"""
import argparse
import hashlib
import json
import re
import sys
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CATALOG_HEADER = ROOT / "lib/AppSupport/RadProUpdate/FirmwareCatalog.h"
POLICY_HEADER = ROOT / "lib/AppSupport/RadProUpdate/UpdatePolicy.h"
REPOSITORY = "Gissio/radpro-installer"
RAW_BASE_URL = f"https://raw.githubusercontent.com/{REPOSITORY}/"
CONTENTS_API_URL = f"https://api.github.com/repos/{REPOSITORY}/contents/"
BEGIN_MARKER = "// BEGIN GENERATED CATALOG"
END_MARKER = "// END GENERATED CATALOG"
# Generic client name; GitHub's API rejects requests without a User-Agent.
USER_AGENT = "radpro-wifi-bridge-catalog-tool"
# Per-request timeout in seconds; images are at most ~80 KiB.
REQUEST_TIMEOUT_S = 30
# The largest image the catalog accepts (bytes); every supported model has at most 256 KiB flash.
MAX_IMAGE_SIZE_BYTES = 256 * 1024


def parse_environments(policy_text):
    """Read the build environment of every supported model from UpdatePolicy.h.

    Args:
        policy_text: Contents of UpdatePolicy.h.

    Returns:
        Environment names in table order, for example ["bosean-fs600", ...].

    Raises:
        ValueError: If the models[] table has no entries.
    """
    table = re.search(r"models\[\]\s*=\s*\{(.*?)\n\};", policy_text, re.S)
    environments = re.findall(r'\{"[^"]+",\s*"([a-z0-9-]+)",\s*0x[0-9a-fA-F]+', table.group(1)) if table else []
    if not environments:
        raise ValueError("No models[] entries found in UpdatePolicy.h")
    return environments


def parse_installer_version(index_html):
    """Extract the Rad Pro release the upstream web installer ships.

    Args:
        index_html: Contents of the installer's index.html.

    Returns:
        The version string, for example "3.2".

    Raises:
        ValueError: If `currentRadProVersion` is missing or not a stable release number.
    """
    match = re.search(r"const currentRadProVersion = '([^']+)';", index_html)
    if not match or not re.fullmatch(r"\d{1,3}\.\d{1,3}(\.\d{1,3})?", match.group(1)):
        raise ValueError("Installer index.html has no stable currentRadProVersion")
    return match.group(1)


def parse_image_locale(filename, environment, version):
    """Return the locale of an upstream image file name.

    Upstream names images `radpro-<environment>-<locale>-<version>.bin`
    (installer index.html, function building `path`).

    Args:
        filename: File name from the installer's firmware directory.
        environment: Build environment the directory belongs to.
        version: Release the catalog is generated for.

    Returns:
        The locale code (for example "de" or "zh_CN"), or None when the name
        belongs to another environment, release, or is not an image.
    """
    pattern = rf"radpro-{re.escape(environment)}-([a-z]{{2,3}}(?:_[A-Z]{{2}})?)-{re.escape(version)}\.bin"
    match = re.fullmatch(pattern, filename)
    return match.group(1) if match else None


def render_catalog(version, commit, images):
    """Render the generated block of FirmwareCatalog.h.

    Args:
        version: Rad Pro release, for example "3.2".
        commit: Full 40-character radpro-installer commit SHA.
        images: Iterable of (environment, locale, size_bytes, sha256_hex) tuples.

    Returns:
        The block text from BEGIN_MARKER through END_MARKER, ending with a newline.

    Raises:
        ValueError: For an invalid commit, size, digest, or a duplicate image.
    """
    if not re.fullmatch(r"[0-9a-f]{40}", commit):
        raise ValueError("Commit must be a full lower-case 40-character SHA")
    seen = set()
    lines = [
        f"{BEGIN_MARKER} (tools/update_radpro_catalog.py; do not edit by hand)",
        "/** Rad Pro release of every image in this catalog. */",
        f'static constexpr const char *kVersion = "{version}";',
        "/** Gissio/radpro-installer commit the images were downloaded from and are served from. */",
        f'static constexpr const char *kSourceCommit = "{commit}";',
        "/** Every flashable image: one per supported model environment and locale. */",
        "static constexpr FirmwareImage images[] = {",
    ]
    for environment, locale, size, digest in images:
        if (environment, locale) in seen:
            raise ValueError(f"Duplicate image {environment}/{locale}")
        # The bridge writes whole 32-bit words; the bootloader rejects other lengths.
        if size <= 0 or size % 4 or size > MAX_IMAGE_SIZE_BYTES:
            raise ValueError(f"Invalid image size {size} for {environment}/{locale}")
        if not re.fullmatch(r"[0-9a-f]{64}", digest):
            raise ValueError(f"Invalid SHA-256 for {environment}/{locale}")
        seen.add((environment, locale))
        lines.append(f'    {{"{environment}", "{locale}", {size}, "{digest}"}},')
    if not seen:
        raise ValueError("Catalog would be empty")
    lines += ["};", END_MARKER]
    return "\n".join(lines) + "\n"


def replace_generated_block(header_text, block):
    """Replace the generated block of FirmwareCatalog.h.

    Args:
        header_text: Current header contents.
        block: New block from render_catalog().

    Returns:
        The header with exactly one block replaced; text outside the markers is kept.

    Raises:
        ValueError: If the markers are missing, repeated, or out of order.
    """
    begin = header_text.find(BEGIN_MARKER)
    end = header_text.find(END_MARKER)
    if begin < 0 or end < begin or header_text.count(BEGIN_MARKER) != 1 or header_text.count(END_MARKER) != 1:
        raise ValueError("FirmwareCatalog.h must contain one BEGIN/END GENERATED CATALOG block")
    end = header_text.index("\n", end) + 1
    return header_text[:begin] + block + header_text[end:]


def fetch(url):
    """Download one URL.

    Args:
        url: HTTPS URL on GitHub.

    Returns:
        The response body as bytes.

    Raises:
        urllib.error.URLError: On network or HTTP errors (after REQUEST_TIMEOUT_S per request).
    """
    request = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
    with urllib.request.urlopen(request, timeout=REQUEST_TIMEOUT_S) as response:
        return response.read(MAX_IMAGE_SIZE_BYTES * 4)


def download_images(commit, version, environments):
    """Download and hash every image of the given environments at one commit.

    Args:
        commit: radpro-installer commit SHA.
        version: Release the installer ships at that commit.
        environments: Build environments to include.

    Returns:
        List of (environment, locale, size_bytes, sha256_hex), sorted by environment order and locale.

    Raises:
        ValueError: If an environment has no image for the release.
        urllib.error.URLError: On download failures.
    """
    images = []
    for environment in environments:
        listing = json.loads(fetch(f"{CONTENTS_API_URL}{environment}/firmware?ref={commit}"))
        found = []
        for entry in listing:
            locale = parse_image_locale(entry.get("name", ""), environment, version)
            if not locale:
                print(f"skip {environment}/{entry.get('name')}", file=sys.stderr)
                continue
            data = fetch(f"{RAW_BASE_URL}{commit}/{environment}/firmware/{entry['name']}")
            found.append((environment, locale, len(data), hashlib.sha256(data).hexdigest()))
        if not found:
            raise ValueError(f"No {version} images for {environment}")
        images += sorted(found, key=lambda image: image[1])
        print(f"{environment}: {len(found)} images", file=sys.stderr)
    return images


def main(argv=None):
    """Regenerate FirmwareCatalog.h from one radpro-installer commit.

    Args:
        argv: Command line arguments without the program name; None reads sys.argv.

    Returns:
        Process exit code: 0 on success.
    """
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--commit", required=True, help="full radpro-installer commit SHA")
    parser.add_argument("--header", type=Path, default=CATALOG_HEADER, help="catalog header to rewrite")
    args = parser.parse_args(argv)
    version = parse_installer_version(fetch(f"{RAW_BASE_URL}{args.commit}/index.html").decode("utf-8"))
    environments = parse_environments(POLICY_HEADER.read_text(encoding="utf-8"))
    images = download_images(args.commit, version, environments)
    header = args.header.read_text(encoding="utf-8")
    args.header.write_text(replace_generated_block(header, render_catalog(version, args.commit, images)), encoding="utf-8")
    print(f"Wrote {len(images)} Rad Pro {version} images to {args.header}", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
