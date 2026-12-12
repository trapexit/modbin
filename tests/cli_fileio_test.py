"""Check input errors and output publication through the real CLI."""

import os
from pathlib import Path
import signal
import stat
import subprocess
import sys
import tempfile

from workspace_test import WORKSPACE_FIELD, make_image, word

if os.name == "posix":
    import resource


WORKSPACE = 0x12345678


def limit_file_size():
    # Let stdio return an error instead of killing the CLI on a full file.
    signal.signal(signal.SIGXFSZ, signal.SIG_IGN)
    resource.setrlimit(resource.RLIMIT_FSIZE, (128, 128))


def run_cli(command, source, target, **kwargs):
    environment = os.environ.copy()
    environment["UBSAN_OPTIONS"] = environment.get("UBSAN_OPTIONS", "") + ":halt_on_error=1"
    return subprocess.run(
        [*command, f"--workspace={WORKSPACE}", str(source), str(target)],
        capture_output=True,
        text=True,
        env=environment,
        **kwargs,
    )


def check_write_failure(command, source, target):
    original = target.read_bytes()
    entries = set(target.parent.iterdir())
    result = run_cli(command, source, target, preexec_fn=limit_file_size)
    assert result.returncode == 1 and "ERROR:" in result.stderr, result
    assert target.read_bytes() == original, result
    assert set(target.parent.iterdir()) == entries, result


def main():
    command = sys.argv[1:]
    if not command:
        raise SystemExit("usage: cli_fileio_test.py [runner ...] modbin")
    with tempfile.TemporaryDirectory(prefix="modbin-fileio-") as temporary:
        directory = Path(temporary)
        source = directory / "input.aif"
        image = make_image()
        source.write_bytes(image)
        source.chmod(0o751)
        result = run_cli(command, source, source)
        assert result.returncode == 0, result
        assert word(source.read_bytes(), WORKSPACE_FIELD) == WORKSPACE, result
        assert set(directory.iterdir()) == {source}, result
        if os.name != "posix":
            return
        assert stat.S_IMODE(source.stat().st_mode) == 0o751, result

        unwritten = directory / "nonseekable.aif"
        result = run_cli(command, "/dev/stdin", unwritten, input="not seekable")
        assert result.returncode == 1 and "seek" in result.stderr, result
        assert not unwritten.exists(), result

        source.write_bytes(image)
        link = directory / "link.aif"
        link.symlink_to(source.name)
        result = run_cli(command, source, link)
        assert result.returncode == 0 and link.is_symlink(), result
        assert word(source.read_bytes(), WORKSPACE_FIELD) == WORKSPACE, result

        # A buffered write fails at close. A larger one can fail in fwrite.
        source.write_bytes(image)
        check_write_failure(command, source, source)
        target = directory / "existing.aif"
        target.write_bytes(b"keep me")
        large = bytearray(image + bytes(128 * 1024))
        large[0x14:0x18] = len(large).to_bytes(4, "big")
        source.write_bytes(large)
        check_write_failure(command, source, target)

        full = Path("/dev/full")
        if full.is_char_device():
            result = run_cli(command, source, full)
            assert result.returncode == 1 and "ERROR:" in result.stderr, result
            assert full.is_char_device(), result


if __name__ == "__main__":
    main()
