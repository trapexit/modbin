# 3DO AIF compression

`modbin --compress` replaces the NOP at offset 0 with an ARM BL to a
decompressor stub. The image layout is a 256-byte header, a word-aligned
compressed stream, the stub, and an optional signature. `--decompress`
restores the NOP and body. Both operations move any signature to the new
end of the image and update its offset. Re-sign a changed image before use.

## Algorithm

The 0x188-byte stub starts at `8 + 4 * sign_extend_24(BL displacement)`.
It reads the payload at `[0x100 .. decomp_start)` as a big-endian byte
stream structured as follows:

1. **Word count** - a single `uint32_t` big-endian: the number of 4-byte words
   of uncompressed body (body begins at offset 0x100; its length is
   `word_count * 4`).

2. **Prediction dictionary (768 bytes, "sparse" encoded)** - 96 control bytes;
   each control byte describes 2 consecutive 4-byte dictionary words. For each
   of those 8 bytes, a bit (LSB-first) says: `1` -> the byte is 0 (omitted from
   the stream), `0` -> the byte is read from the stream as a literal. Result is
   a flat 768-byte array interpreted as three 256-byte "zones".

3. **Body** - a stream of `(control_byte, payload...)` groups. One control byte
   per output 4-byte word. Each output byte uses 2 bits of the control
   (position 0 = bits 0-1, pos 1 = bits 2-3, pos 2 = bits 4-5, pos 3 = bits 6-7):
   - `code == 0` -> read literal byte from stream
   - `code == 1` -> byte = `zone0[prev_byte]`
   - `code == 2` -> byte = `zone1[prev_byte]`
   - `code == 3` -> byte = `zone2[prev_byte]`

   `prev_byte` is the last byte emitted (persists across word boundaries;
   initial value 0). This is an order-1 Markov predictor with 3 candidate
   "next bytes" per context.

Worst-case expansion: a word of 4 all-literal bytes costs 1 + 4 = 5 bytes.
Best case: a fully-predicted word costs 1 byte (the control byte).

The encoder chooses up to three distinct predictions per context,
ranking candidates by frequency minus dictionary cost. A zero entry
costs nothing; a nonzero entry costs one byte. Only positive savings
are selected, with ties going to the smaller byte. Unused entries are
zero. The encoder pads a partial final body word with zero bytes, which
remain in the decoded body. Stream alignment padding is not decoded.

## Stub layout and memory requirements

All offsets below are relative to the start of the image unless marked
as stub offsets.

| Stub offset | Contents |
| --- | --- |
| `0x00` | Branch to the setup code at stub offset `0x14` |
| `0x04` | Format version `1` |
| `0x08` | `decomp_start`, the stub's own offset |
| `0x0C` | `decompressed_end = 0x100 + 4 * word_count` |
| `0x10` | `scratch_delta`, the distance to relocate the stream |

The setup code copies the tail at stub offsets `[0x5C, 0x188)` to
`decomp_start + scratch_delta` and jumps there. The relocated code
copies the stream backward so that its first byte lands at
`0x100 + scratch_delta`. It builds the dictionary on the stack, decodes
the body forward from `0x100`, restores the NOP, and returns.

Two independent conditions must hold:

1. **The decoder must not overwrite unread input.** After writing `m`
   words, let `i(m)` count all stream bytes consumed, including the word
   count, dictionary, controls, and literals. The displacement must be
   at least the maximum of `4*m - i(m)` over the whole stream. Checking
   only the final size difference misses a highly compressible prefix
   followed by a literal-heavy suffix.
2. **The relocated code must fit in the loaded image.** The tail ends
   at `decomp_start + scratch_delta + (0x188 - 0x5C)`. Portfolio's
   [LoadCode](https://github.com/trapexit/portfolio_os/blob/master/src/filesystem/LoadFile.c#L305-L338)
   reserves the larger of the file size and `RO + RW + round_up_16(ZI)`.
   The compressed file without its optional signature ends before the
   relocated tail. `modbin` therefore requires the header sizes alone
   to cover the tail, even if a signature is present. `--reset` can
   remove that signature after compression.

For a shrinking image, `modbin` sets `scratch_delta` to
`decompressed_end - decomp_start + 0x400`. This puts the relocated
code above the decoded body. If either condition fails or compression
does not save space, `modbin` warns and retains the original image
before applying other requested header edits.
