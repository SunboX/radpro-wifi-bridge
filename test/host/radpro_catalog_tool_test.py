# SPDX-FileCopyrightText: 2026 André Fiedler
# SPDX-License-Identifier: GPL-3.0-or-later
"""Check tools/update_radpro_catalog.py without network access.

Covers parsing of the supported environments, the installer version and upstream
image names, catalog rendering and validation, generated-block replacement, and
that the committed FirmwareCatalog.h block is exactly what the tool renders.
"""
import argparse
import importlib.util
import re
from pathlib import Path

root = Path(__file__).resolve().parents[2]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--cxx')
parser.add_argument('--sdk')
parser.parse_known_args()

spec = importlib.util.spec_from_file_location('update_radpro_catalog', root / 'tools/update_radpro_catalog.py')
tool = importlib.util.module_from_spec(spec)
spec.loader.exec_module(tool)

COMMIT = '0123456789abcdef0123456789abcdef01234567'
DIGEST = 'ab' * 32


def expect_error(function, *args):
    """Assert that a call raises ValueError.

    Args:
        function: Callable under test.
        *args: Positional arguments for the call.

    Raises:
        AssertionError: If the call returns normally.
    """
    try:
        function(*args)
    except ValueError:
        return
    raise AssertionError(f'{function.__name__}{args!r} did not raise ValueError')


def test_parsers():
    """Parse the real model table, installer versions and upstream image names."""
    environments = tool.parse_environments((root / 'lib/AppSupport/RadProUpdate/UpdatePolicy.h').read_text())
    assert environments == ['bosean-fs600', 'bosean-fs1000', 'bosean-fs5000', 'gq-gmc800'], environments
    expect_error(tool.parse_environments, 'static constexpr int nothing = 0;')
    assert tool.parse_installer_version("        const currentRadProVersion = '3.2';\n") == '3.2'
    assert tool.parse_installer_version("const currentRadProVersion = '3.1.1';") == '3.1.1'
    expect_error(tool.parse_installer_version, "const currentRadProVersion = '3.1beta1';")
    expect_error(tool.parse_installer_version, '<html></html>')
    assert tool.parse_image_locale('radpro-bosean-fs5000-de-3.2.bin', 'bosean-fs5000', '3.2') == 'de'
    assert tool.parse_image_locale('radpro-gq-gmc800-zh_CN-3.2.bin', 'gq-gmc800', '3.2') == 'zh_CN'
    for name in ('radpro-bosean-fs5000-de-3.1.1.bin', 'radpro-bosean-fs500-de-3.2.bin', 'radpro-gq-gmc800v2-de-3.2.bin',
                 'radpro-bosean-fs5000-../de-3.2.bin', 'radpro-bosean-fs5000-de-3.2.bin.sig', 'README.md'):
        environment = 'gq-gmc800' if 'gmc' in name else 'bosean-fs5000'
        assert tool.parse_image_locale(name, environment, '3.2') is None, name
    # The version is matched literally: "3.2" must not match "3x2".
    assert tool.parse_image_locale('radpro-bosean-fs5000-de-3x2.bin', 'bosean-fs5000', '3.2') is None


def test_render_and_replace():
    """Render a catalog, reject invalid input, and replace only the generated block."""
    block = tool.render_catalog('3.2', COMMIT, [('bosean-fs600', 'de', 43008, DIGEST), ('bosean-fs600', 'en', 43008, DIGEST)])
    assert block.startswith(tool.BEGIN_MARKER) and block.endswith(tool.END_MARKER + '\n')
    assert 'static constexpr const char *kVersion = "3.2";' in block
    assert f'static constexpr const char *kSourceCommit = "{COMMIT}";' in block
    assert f'    {{"bosean-fs600", "en", 43008, "{DIGEST}"}},' in block
    expect_error(tool.render_catalog, '3.2', 'main', [('bosean-fs600', 'de', 4, DIGEST)])
    expect_error(tool.render_catalog, '3.2', COMMIT, [])
    expect_error(tool.render_catalog, '3.2', COMMIT, [('bosean-fs600', 'de', 6, DIGEST)])
    expect_error(tool.render_catalog, '3.2', COMMIT, [('bosean-fs600', 'de', 0, DIGEST)])
    expect_error(tool.render_catalog, '3.2', COMMIT, [('bosean-fs600', 'de', 4, 'AB' * 32)])
    expect_error(tool.render_catalog, '3.2', COMMIT, [('bosean-fs600', 'de', 4, DIGEST), ('bosean-fs600', 'de', 8, DIGEST)])
    header = f'// head\n{tool.BEGIN_MARKER} old\nold line\n{tool.END_MARKER}\n// tail\n'
    assert tool.replace_generated_block(header, block) == '// head\n' + block + '// tail\n'
    expect_error(tool.replace_generated_block, '// no markers\n', block)
    expect_error(tool.replace_generated_block, header + header, block)
    expect_error(tool.replace_generated_block, f'{tool.END_MARKER}\n{tool.BEGIN_MARKER}\n', block)


def test_committed_catalog_matches_tool():
    """The committed generated block must be byte-identical to what the tool renders from its own entries."""
    header = (root / 'lib/AppSupport/RadProUpdate/FirmwareCatalog.h').read_text()
    version = re.search(r'kVersion = "([^"]+)";', header).group(1)
    commit = re.search(r'kSourceCommit = "([0-9a-f]{40})";', header).group(1)
    images = [(env, locale, int(size), digest)
              for env, locale, size, digest in re.findall(r'\{"([a-z0-9-]+)", "([A-Za-z_]+)", (\d+), "([0-9a-f]{64})"\}', header)]
    rendered = tool.render_catalog(version, commit, images)
    assert tool.replace_generated_block(header, rendered) == header, 'FirmwareCatalog.h block was edited by hand'
    environments = tool.parse_environments((root / 'lib/AppSupport/RadProUpdate/UpdatePolicy.h').read_text())
    assert sorted({image[0] for image in images}) == sorted(environments), 'Every supported model needs images'


test_parsers()
test_render_and_replace()
test_committed_catalog_matches_tool()
print('Rad Pro catalog tool checks passed')
