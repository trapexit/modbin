"""Exercise modbin's command-line options on a real AIF image."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile

from workspace_test import check_signed, make_image

# Option name, byte offset and width in the on-disk AIF header.
FIELDS = (
    ("workspace", 0x2C, 4),
    ("revision", 0x95, 1),
    ("subsystype", 0x88, 1),
    ("type", 0x89, 1),
    ("pri", 0x8A, 1),
    ("version", 0x94, 1),
    ("flags", 0xA4, 1),
    ("osversion", 0xA5, 1),
    ("osrevision", 0xA6, 1),
    ("stack", 0xA8, 4),
    ("freespace", 0xAC, 4),
    ("maxusecs", 0xB8, 4),
)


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


def check_precedence(command, source):
    result = run_cli(command, "-h", "-V")
    assert "modbin version:" in result.stdout and "Usage:" not in result.stdout, result

    target = source.with_name("edits.aif")
    run_cli(command, "--nodebug", source, target)
    disabled = target.read_bytes()
    run_cli(command, "--nodebug", "--debug", source, target)
    assert target.read_bytes() == disabled

    # Reset must clear ordinary edits; signing must see the final workspace.
    result = run_cli(
        command, "--sign=app", "--workspace=0", "--reset", "--pri=23", source, target
    )
    image = target.read_bytes()
    assert image[0x8A] == 0, result
    check_signed(image, source.read_bytes(), 0, "app", result)


def check_field_values(command, source):
    target = source.with_name("fields.aif")
    for pattern in ("max", "zero", "distinct"):
        options = []
        expected = bytearray(source.read_bytes())
        for name, offset, width in FIELDS:
            if pattern == "max":
                value = (1 << (8 * width)) - 1
                options.append(f"--{name}={value:#x}")
            elif pattern == "zero":
                value = 0
                options.extend([f"--{name}", "0"])
            else:
                value = offset
                options.append(f"--{name}=0{value:o}")
            expected[offset : offset + width] = value.to_bytes(width, "big")

        # A valid repeated option uses its final value.
        result = run_cli(command, "--revision=1", *options, source, target)
        assert target.read_bytes() == expected, result


def check_numeric_errors(command, source):
    target = source.with_name("preserve.aif")
    target.write_bytes(b"preserve me")
    for name, _, width in FIELDS:
        overflow = 1 << (8 * width)
        result = run_cli(command, f"--{name}={overflow}", source, target, expected=1)
        assert f"--{name}" in result.stderr and not result.stdout, result
        assert target.read_bytes() == b"preserve me"

    # No input processing, even when a later option replaces the invalid one.
    missing = source.with_name("missing.aif")
    for options in (
        ("--revision", "256", "--revision=0"),
        ("--workspace=1", "--workspace=0x100000000"),
        ("--workspace=0x100000000", "--workspace=1"),
        ("--workspace", " \t-1"),
        ("--workspace= -18446744073709551615",),
        ("--revision= -0",),
        ("--revision=08",),
        ("--stack=18446744073709551616",),
    ):
        result = run_cli(command, "--compress", *options, missing, target, expected=1)
        assert "unsigned" in result.stderr and not result.stdout, result
        assert target.read_bytes() == b"preserve me"


def main():
    command = sys.argv[1:]
    if not command:
        raise SystemExit("usage: cli_options_test.py [runner ...] modbin")
    with tempfile.TemporaryDirectory(prefix="modbin-options-") as temporary:
        source = Path(temporary) / "input.aif"
        source.write_bytes(make_image())
        check_inspection(command, source)
        check_positionals(command, source)
        check_precedence(command, source)
        check_field_values(command, source)
        check_numeric_errors(command, source)


if __name__ == "__main__":
    main()
