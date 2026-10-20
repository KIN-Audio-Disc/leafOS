/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * ops_codec — table-driven KDP v2 wire codec for the KIN op spine.
 *
 * The op table (ops/ops.json) is the single source: this codec walks the
 * generated field schema (ops/generated/ops_table.inc, GFX_FIELD_ROW) and
 * holds NO per-op encode or decode logic. Adding an op to ops.json and
 * regenerating makes it encode, decode and round-trip with no C change here.
 *
 * Call shape mirrors the hand-rolled KIN encoder (kdp_encoder_t in
 * KIN_Apollo510D_Lite_Template/src/kdp_encoder.h) on purpose: init / reset /
 * ok / length plus bool-returning encode functions and a sticky overflow flag,
 * so step 5 (the engine consuming this instead) is mechanical.
 *
 * Where the hand-rolled encoder's semantics were not obvious from its code,
 * ops.json is authoritative. Two deviations are deliberate and documented:
 *   1. Every encode failure sets the sticky overflow flag — including API
 *      misuse (unknown opcode, wrong scalar count, out-of-range scalar).
 *      The hand-rolled encoder has one exception (NULL transform matrix is
 *      refused without poisoning); this codec poisons uniformly.
 *   2. The `reserved` byte of the gradient ops is written from the caller's
 *      scalar, not forced to 0. Pass 0 for byte parity with kdp_encoder.c.
 *
 * Conventions (generic rules, written once — no per-op branches):
 *   * Scalar rows (u8/i16/u16/u32/i32) consume one int64_t each, in order.
 *     Values are range-checked against the field type.
 *   * A `blob`/`stops` tail row takes its length from the nearest preceding
 *     scalar row named len, n or count (text.len, res_chunk.n, font_face.n,
 *     gradient count). That scalar's passed value is IGNORED and replaced by
 *     the blob-derived length, clamped to the field type — exactly the
 *     clamping the hand-rolled encoder applies (text/font/gradient to 255).
 *     `stops` consumes count*3 bytes (one stop is GFX_CODEC_STOP_BYTES).
 *   * A `blob` row with no preceding len/n/count scalar (transform.matrix36)
 *     is fixed-size: blob_len must equal GFX_CODEC_TRANSFORM_MATRIX_BYTES.
 *   * Opcodes >= GFX_CODEC_EXTENSION_FIRST carry a u8 payload-length prefix
 *     (the KDP forward-compatibility rule); the schema describes the payload.
 *   * An opcode with no field rows at all (log_i32: a wasm import with no wire
 *     op) can never be encoded; on decode it skips like any unknown extension.
 */
#ifndef GYRFALCON_OPS_CODEC_H
#define GYRFALCON_OPS_CODEC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * KDP wire version this codec emits and accepts. Must equal KDP_VERSION in
 * the KIN checkout (src/kdp_protocol.h); the parity test static-asserts it.
 */
#define GFX_KDP_VERSION 2U

/* KDP chunk header: version, frame_seq, chunk_index, chunk_count, flags, reserved. */
#define GFX_CODEC_HEADER_SIZE 6U

/*
 * Largest scalar vector any op in ops.json needs (res_declare and triangle
 * need 7). Decode fails rather than truncates if a regenerated table ever
 * exceeds this.
 */
#define GFX_CODEC_MAX_SCALARS 8U

/*
 * One gradient stop on the wire: u8 position + u16 colour, little-endian
 * (ops.json doc for gradient_linear; kdp_gradient_stop_t in kdp_protocol.h).
 */
#define GFX_CODEC_STOP_BYTES 3U

/*
 * transform carries `blob matrix36`: 9 x i32 little-endian, row-major
 * (ops.json doc, kdp_encode_transform). The generated schema marks blob rows
 * 0 bytes, so the one fixed tail size the table cannot express lives here, in
 * exactly one place, instead of in a per-op branch.
 */
#define GFX_CODEC_TRANSFORM_MATRIX_BYTES 36U

/* Extension range: opcodes at or above this carry a u8 payload-length prefix. */
#define GFX_CODEC_EXTENSION_FIRST 0xC0U

typedef struct {
    uint8_t *buffer;
    size_t capacity;
    size_t length;
    bool overflow;
} gfx_codec_t;

/*
 * Bind a codec to a buffer. A NULL buffer or zero capacity yields a codec
 * that is permanently in overflow (same contract as kdp_encoder_init).
 */
void gfx_codec_init(gfx_codec_t *codec, uint8_t *buffer, size_t capacity);

/* Rewind to empty and clear the sticky overflow flag. */
void gfx_codec_reset(gfx_codec_t *codec);

/* False once any write has failed to fit (or any encode call was refused). */
bool gfx_codec_ok(const gfx_codec_t *codec);

/* Bytes written so far. Meaningful only while gfx_codec_ok(). */
size_t gfx_codec_length(const gfx_codec_t *codec);

/*
 * Emit the 6-byte chunk header: version (= GFX_KDP_VERSION), frame_seq,
 * chunk_index, chunk_count, flags, reserved (= 0).
 */
bool gfx_encode_header(gfx_codec_t *codec, uint8_t frame_seq, uint8_t chunk_index,
                       uint8_t chunk_count, uint8_t flags);

/*
 * Encode one op by walking its generated field schema. `scalars` holds one
 * int64_t per scalar (u8/i16/u16/u32/i32) schema row, in order — including a
 * slot for a len/n/count row whose value is then ignored (the length is
 * derived from blob_len, clamped; see above). `blob`/`blob_len` carry the
 * single variable tail, if the op has one; pass NULL/0 when it has none.
 */
bool gfx_encode_op(gfx_codec_t *codec, uint8_t opcode, const int64_t *scalars,
                   size_t nscalars, const uint8_t *blob, size_t blob_len);

/*
 * Terminate a frame: opcode 0x00 followed by the CRC-16 of every display-list
 * byte written so far. Implemented through gfx_encode_op (the schema holds
 * end_frame's u16 crc16 row), so the walk stays single-sourced.
 */
bool gfx_encode_end_frame(gfx_codec_t *codec);

/*
 * CRC-16/ARC (reflected poly 0xA001, init 0x0000, no final XOR) — the frozen
 * v2 frame integrity check. Check value for "123456789" is 0xBB3D. A
 * standalone copy of kdp_crc16 so this codec depends on nothing outside
 * gyrfalcon/; the parity test proves the two agree.
 */
uint16_t gfx_crc16(const uint8_t *data, size_t length);

typedef struct {
    uint8_t version;
    uint8_t frame_seq;
    uint8_t chunk_index;
    uint8_t chunk_count;
    uint8_t flags;
    uint8_t reserved;
} gfx_chunk_header_t;

/*
 * Decode the 6-byte chunk header. Fails (cursor untouched) on a short buffer
 * or a version other than GFX_KDP_VERSION.
 */
bool gfx_decode_header(const uint8_t **cursor, size_t *remaining,
                       gfx_chunk_header_t *out);

typedef struct {
    uint8_t opcode;
    int64_t scalars[GFX_CODEC_MAX_SCALARS];
    size_t nscalars;
    /* Zero-copy tail: points into the decoded buffer, NULL when blob_len == 0. */
    const uint8_t *blob;
    size_t blob_len;
    /*
     * True when the opcode is an unknown extension (>=
     * GFX_CODEC_EXTENSION_FIRST, no schema row): skipped blind via its length
     * byte, raw payload in blob/blob_len, nscalars == 0.
     */
    bool unknown_extension;
} gfx_op_t;

/*
 * Decode one op: advance the cursor past it, or fail leaving cursor and
 * remaining untouched on a truncated buffer, an unknown core opcode, or a
 * corrupt length. Never reads past the remaining bytes.
 */
bool gfx_decode_op(const uint8_t **cursor, size_t *remaining, gfx_op_t *out);

/*
 * Introspection over the generated table, so tests (and later the engine)
 * can cover every opcode without naming them one by one.
 */
size_t gfx_op_count(void);
bool gfx_op_info(size_t index, uint8_t *opcode_out, const char **name_out);
size_t gfx_op_field_count(uint8_t opcode);
bool gfx_op_field_info(uint8_t opcode, size_t field_index, const char **type_out,
                       const char **name_out, unsigned *bytes_out,
                       unsigned *signed_out);

#endif /* GYRFALCON_OPS_CODEC_H */
