"""Check 3DO header edits and display through the real CLI."""

from datetime import datetime, timezone
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

from workspace_test import HEADER_BYTES, WORKSPACE_FIELD, make_image, word


def run_cli(command, image, *options, expect=0):
    environment = dict(os.environ, TZ="UTC", LC_ALL="C")
    environment["UBSAN_OPTIONS"] = environment.get("UBSAN_OPTIONS", "") + ":halt_on_error=1"
    with tempfile.TemporaryDirectory(prefix="modbin-header-") as temporary:
        source = Path(temporary) / "input.aif"
        target = Path(temporary) / "output.aif"
        source.write_bytes(image)
        result = subprocess.run(
            [*command, *options, str(source), str(target)],
            capture_output=True,
            text=True,
            env=environment,
        )
        assert result.returncode == expect, result
        if expect != 0:
            return None, result.stderr
        return target.read_bytes(), result.stdout


def check_time(command, image):
    _, display = run_cli(command, image)
    assert "  time: 0 [Fri Jan  1 00:00:00 1993]" in display.splitlines(), display

    epoch = int(datetime(1993, 1, 1, tzinfo=timezone.utc).timestamp())
    before = int(time.time())
    output, _ = run_cli(command, image, "--time")
    after = int(time.time())
    stamped = word(output, 0xE0) + epoch
    assert before <= stamped <= after, (before, stamped, after)


def check_debug(command, image):
    for option, state, instruction in (
        ("--debug", "enabled", 0xEF00010A),
        ("--nodebug", "disabled", 0xE1A02002),
    ):
        output, display = run_cli(command, image, option)
        assert word(output, 0x40) == instruction, option
        assert f"  debugging {state}: 0x{instruction:08x}" in display.splitlines(), display


def check_revision(command, image):
    output, display = run_cli(
        command, image, "--version=23", "--revision=171", "--osrevision=42"
    )
    assert output[0x95] == 171, output[0x95]
    assert "  revision: 0xab (171)" in display.splitlines(), display
    reset, _ = run_cli(command, output, "--reset")
    assert reset[0x95] == 0, reset[0x95]


def check_marker(command, image):
    for workspace, marked in ((0x41000000, True), (0x81000000, False)):
        output, display = run_cli(command, image, f"--workspace={workspace}")
        assert word(output, WORKSPACE_FIELD) == workspace, workspace
        assert ("3DO header:" in display.splitlines()) == marked, display

    # Setters and --reset touch only the marker bit of the workspace word.
    fixture = image.copy()
    fixture[WORKSPACE_FIELD : WORKSPACE_FIELD + 4] = (0x01ABCDEF).to_bytes(4, "big")
    named, _ = run_cli(command, fixture, "--name=x")
    assert word(named, WORKSPACE_FIELD) == 0x41ABCDEF, hex(word(named, WORKSPACE_FIELD))
    reset, _ = run_cli(command, named, "--reset")
    assert word(reset, WORKSPACE_FIELD) == 0x01ABCDEF, hex(word(reset, WORKSPACE_FIELD))


def signed(image, offset, size, trailer):
    fixture = image.copy() + trailer
    fixture[0xB0:0xB8] = offset.to_bytes(4, "big") + size.to_bytes(4, "big")
    return fixture


def check_signature_bounds(command, image):
    end = len(image)
    for label, offset, size, trailer in (
        ("past end", end - 16, 64, b""),
        ("in header", 8, end + 56, bytes(64)),
        ("no offset", 0, 64, bytes(64)),
        ("trailing data", end, 64, bytes(65)),
        ("size wraps", end, 0xFFFFFFFF, bytes(64)),
    ):
        _, errors = run_cli(command, signed(image, offset, size, trailer), expect=1)
        assert "does not appear to be a valid AIF file" in errors, (label, errors)

    # A signature shorter than a display row prints only its own bytes.
    fixture = signed(image, end, 20, bytes(range(1, 21)))
    _, display = run_cli(command, fixture)
    lines = display.splitlines()
    first = lines.index("  signature: " + bytes(range(1, 17)).hex())
    assert lines[first + 1].strip() == bytes(range(17, 21)).hex(), display

    reset, _ = run_cli(command, fixture, "--reset")
    assert bytes(reset[HEADER_BYTES:]) == bytes(image[HEADER_BYTES:]), len(reset)


def check_flags(command, image):
    for flags, names in (
        (0, "none"),
        (0x01, "permstack"),
        (0x08, "lunch"),
        (0x12, "privilege,noresetok"),
        (0x30, "noresetok,datadiscok"),
        (0x3F, "permstack,privilege,userapp,lunch,noresetok,datadiscok"),
        (0x80, "unknown:0x80"),
        (0xC4, "userapp,unknown:0xc0"),
    ):
        _, display = run_cli(command, image, f"--flags={flags}")
        expected = f"  flags: 0x{flags:02x} ({flags}) [{names}]"
        assert expected in display.splitlines(), display


def check_unsigned_fields(command, image):
    fixture = image.copy()
    fixture[0xE0:0xE4] = b"\xff" * 4
    _, display = run_cli(
        command, fixture, "--stack=2147483648", "--freespace=4294967295", "--maxusecs=4000000000"
    )
    assert "  time: 4294967295 [" in display, display
    for field, value in (
        ("stack size", 2147483648),
        ("freespace", 4294967295),
        ("max usecs", 4000000000),
    ):
        assert f"  {field}: 0x{value:08x} ({value})" in display.splitlines(), display


def check_name(command, image):
    fixture = image.copy()
    fixture[0xC0:0xE0] = b"x" * 31 + b"\0"
    fixture[0xE0:0xE4] = b"\x01\x02\x03\x04"
    for name in ("new", "a" * 31, "b" * 32):
        output, _ = run_cli(command, fixture, f"--name={name}")
        expected = name[:31].encode().ljust(32, b"\0")
        assert output[0xC0:0xE0] == expected, output[0xC0:0xE0]
        assert output[0xE0:0xE4] == fixture[0xE0:0xE4], name


def main():
    command = sys.argv[1:]
    if not command:
        raise SystemExit("usage: cli_header_test.py [runner ...] modbin")
    image = bytearray(make_image())
    image[WORKSPACE_FIELD] = 0x40
    check_time(command, image)
    check_debug(command, image)
    check_revision(command, image)
    check_marker(command, image)
    check_flags(command, image)
    check_unsigned_fields(command, image)
    check_name(command, image)
    check_signature_bounds(command, image)


if __name__ == "__main__":
    main()
