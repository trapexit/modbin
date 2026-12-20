"""Exercise the Portfolio decompressor's space requirements through the CLI."""

from pathlib import Path
import struct
import sys
import tempfile

from workspace_test import (
    HEADER_BYTES,
    SIGNATURE_OFFSET_FIELD,
    SIGNATURE_SIZE_FIELD,
    WORKSPACE_FIELD,
    make_image,
    run_cli,
    word,
)

STUB_BYTES = 0x188
TAIL_BYTES = STUB_BYTES - 0x5C
MARGIN = 0x400


def image(body, *, ro=None, rw=0, zi=2048, signature=b""):
    header = bytearray(make_image()[:HEADER_BYTES])
    end = HEADER_BYTES + len(body)
    struct.pack_into(">IIII", header, 0x14, end if ro is None else ro, rw, 0, zi)
    if signature:
        header[WORKSPACE_FIELD] = 0x40
        struct.pack_into(">II", header, SIGNATURE_OFFSET_FIELD, end, len(signature))
    return bytes(header) + body + signature


def check_declined(command, directory, original, label, reason="more scratch"):
    result, context = run_cli(command, directory, original, ["--compress"], label)
    assert result == original, context
    assert "compression declined" in context and reason in context, context


def check_round_trip(command, directory, original, expected, label):
    packed, context = run_cli(command, directory, original, ["--compress"], label)
    assert len(packed) < len(original) and packed[0] == 0xEB, context
    stub = 8 + 4 * (word(packed, 0) & 0xFFFFFF)
    start, end, delta = struct.unpack_from(">III", packed, stub + 8)
    sig_size = word(expected, SIGNATURE_SIZE_FIELD)
    assert start == stub and end == len(expected) - sig_size, context
    assert delta == end - start + MARGIN, context
    assert len(packed) == stub + STUB_BYTES + sig_size, context
    if sig_size:
        assert word(packed, SIGNATURE_OFFSET_FIELD) == stub + STUB_BYTES, context
        assert packed[-sig_size:] == expected[-sig_size:], context

    again, context = run_cli(command, directory, packed, ["--compress"], label + "-again")
    assert again == packed and "compression declined" not in context, context
    decoded, context = run_cli(command, directory, packed, ["--decompress"], label + "-decode")
    assert decoded == expected, context
    return packed


def check_loader(command, directory):
    body = bytes(4096)
    end = HEADER_BYTES + len(body)
    required = end + MARGIN + TAIL_BYTES
    # Only ZI is rounded up. The relocated code starts exactly at stub + delta.
    ro = 128
    zi = 1297
    rw = required - ro - 1312
    exact = image(body, ro=ro, rw=rw, zi=zi)
    packed = check_round_trip(command, directory, exact, exact, "exact-fit")
    short = image(body, ro=ro, rw=rw - 1, zi=zi)
    check_declined(command, directory, short, "one-byte-short")
    unsafe = packed[:4] + short[4:HEADER_BYTES] + packed[HEADER_BYTES:]
    check_declined(command, directory, unsafe, "unsafe-recompression")
    check_declined(command, directory, exact[:0x10] + bytes(4) + exact[0x14:], "invalid-exit")
    check_declined(command, directory, image(body, zi=0), "no-zi")
    # Even if a large trailer supplies space now, --reset could strip it later.
    check_declined(command, directory, image(body, zi=0, signature=bytes(8192)), "trailer")
    for label, fields in (
        ("small-ro", {"ro": 127, "rw": required}),
        ("negative-ro", {"ro": 0x80000000}),
        ("negative-rw", {"rw": 0xFFFFFFFF}),
        ("negative-zi", {"zi": 0x80000000}),
        ("prefix-overflow", {"ro": 0x7FFFFFFF, "zi": 0}),
        ("sum-overflow", {"rw": 0x7FFFFFFF}),
        ("round-overflow", {"zi": 0x7FFFFFFF}),
    ):
        check_declined(command, directory, image(body, **fields), label)


def check_warnings(command, directory, signed):
    stale = "existing signature no longer matches"
    packed, context = run_cli(command, directory, signed, ["--compress"], "warn-compress")
    assert stale in context, context
    _, context = run_cli(command, directory, packed, ["--compress"], "warn-recompress")
    assert stale not in context, context
    _, context = run_cli(command, directory, packed, ["--decompress"], "warn-decompress")
    assert stale in context, context

    # The stub ends a compressed image, so its last word is never 0xFFFFFFFF.
    unsigned = image(bytes(range(256)) * 16 + b"\xff" * 4)
    for options in (["--compress", "--sign=app"], ["--sign=app"]):
        _, context = run_cli(command, directory, unsigned, options, "warn-sign")
        assert "WARNING" not in context, context


def main():
    command = sys.argv[1:]
    if not command:
        raise SystemExit("usage: cli_compress_test.py [runner ...] modbin")
    with tempfile.TemporaryDirectory(prefix="modbin-compress-") as temporary:
        directory = Path(temporary)
        check_loader(command, directory)
        # Zeroes need 100 stream header bytes plus one byte per word. At 656
        # bytes the encoded stream and stub exactly equal the original body.
        for size in (0, 652, 656):
            check_declined(command, directory, image(bytes(size)), f"growth-{size}",
                           "would not be smaller")

        # Unique byte pairs force literals after the zero run. The decoder's
        # peak write-ahead then exceeds the final saving plus the margin.
        suffix = bytes(b for x in range(1, 65) for y in range(65, 193) for b in (x, y))
        check_declined(command, directory, image(bytes(32768) + suffix), "write-ahead")

        signature = bytes(range(64))
        aligned = image(bytes(range(256)) * 16, signature=signature)
        check_round_trip(command, directory, aligned, aligned, "aligned-signed")

        body = b"abcd" * 1024 + b"z"
        original = image(body, signature=signature)
        expected = image(body + bytes(3), ro=HEADER_BYTES + len(body), signature=signature)
        check_round_trip(command, directory, original, expected, "padded-signed")
        check_warnings(command, directory, aligned)


if __name__ == "__main__":
    main()
