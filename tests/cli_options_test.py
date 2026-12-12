"""Exercise modbin's command-line options on a real AIF image."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile

from workspace_test import make_image


def run_cli(command, *args, expected=0):
    environment = os.environ.copy()
    environment["UBSAN_OPTIONS"] = environment.get("UBSAN_OPTIONS", "") + ":halt_on_error=1"
    result = subprocess.run(
        [*command, *args], capture_output=True, text=True, env=environment, check=False
    )
    assert result.returncode == expected, result
    return result


def check_inspection(command, source):
    original = source.read_bytes()
    result = run_cli(command, source)
    assert "compressed: no" in result.stdout, result
    result = run_cli(command, "--name=preview", source)
    assert "name: preview" in result.stdout, result
    assert source.read_bytes() == original


def check_positionals(command, source):
    target = source.with_name("copy.aif")
    extra = source.with_name("extra.aif")
    for args in ((source, target, extra), (source, "--", target, extra)):
        result = run_cli(command, *args, expected=1)
        assert "too many" in result.stderr and not result.stdout, result
        assert not target.exists() and not extra.exists()

    run_cli(command, "--", source, target)
    assert target.read_bytes() == source.read_bytes()


def main():
    command = sys.argv[1:]
    if not command:
        raise SystemExit("usage: cli_options_test.py [runner ...] modbin")
    with tempfile.TemporaryDirectory(prefix="modbin-options-") as temporary:
        source = Path(temporary) / "input.aif"
        source.write_bytes(make_image())
        check_inspection(command, source)
        check_positionals(command, source)


if __name__ == "__main__":
    main()
