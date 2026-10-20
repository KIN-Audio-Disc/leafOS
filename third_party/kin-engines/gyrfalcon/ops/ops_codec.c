/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * ops_codec — table-driven KDP v2 wire codec. See ops_codec.h for the rules.
 *
 * There is deliberately no per-op function in this file: encode and decode
 * both walk kFieldTable (built from the generated GFX_FIELD_ROW schema). A
 * `case OP_RECT:` anywhere below would be the bug this file exists to remove.
 */
#include "ops_codec.h"

#include <string.h>

/* ---- generated schema, expanded into static tables ------------------------ */
/*
 * ops_table.inc mixes #define lines with GFX_OP_ROW / GFX_FIELD_ROW rows, so
 * it is included twice with the unwanted macro defined away to nothing. The
 * opcode #defines land at file scope (or inside the braces — both are legal
 * for the preprocessor, which runs before parsing) and are simply redefined
 * identically the second time.
 */
typedef struct {
    const char *op;
    uint8_t opcode;
    const char *kind;
} gfx_op_desc_t;

typedef struct {
    const char *op;
    const char *type;
    const char *name;
    unsigned bytes;
    unsigned is_signed;
} gfx_field_desc_t;

#define GFX_OP_ROW(nm, ident, oc, kind, wasm, sig, eng) { #nm, (uint8_t)(oc), #kind },
#define GFX_FIELD_ROW(op, type, name, nbytes, sgn)
static const gfx_op_desc_t kOpTable[] = {
#include "generated/ops_table.inc"
};
#undef GFX_OP_ROW
#undef GFX_FIELD_ROW

#define GFX_OP_ROW(nm, ident, oc, kind, wasm, sig, eng)
#define GFX_FIELD_ROW(op, type, name, nbytes, sgn) \
    { #op, #type, #name, (unsigned)(nbytes), (unsigned)(sgn) },
static const gfx_field_desc_t kFieldTable[] = {
#include "generated/ops_table.inc"
};
#undef GFX_OP_ROW
#undef GFX_FIELD_ROW

#define GFX_OP_COUNT (sizeof kOpTable / sizeof kOpTable[0])
#define GFX_FIELD_COUNT (sizeof kFieldTable / sizeof kFieldTable[0])

/* ---- field kinds: the ONLY branch points in the walk ---------------------- */
typedef enum {
    FK_U8,
    FK_I16,
    FK_U16,
    FK_U32,
    FK_I32,
    FK_BLOB,  /* variable tail; length from preceding len/n/count scalar */
    FK_STOPS, /* gradient stop tail; count*GFX_CODEC_STOP_BYTES */
    FK_NONE,  /* the empty-op marker row (clip_reset, transform_reset) */
    FK_UNKNOWN
} field_kind_t;

static field_kind_t classify(const char *type) {
    if (strcmp(type, "u8") == 0) {
        return FK_U8;
    }
    if (strcmp(type, "i16") == 0) {
        return FK_I16;
    }
    if (strcmp(type, "u16") == 0) {
        return FK_U16;
    }
    if (strcmp(type, "u32") == 0) {
        return FK_U32;
    }
    if (strcmp(type, "i32") == 0) {
        return FK_I32;
    }
    if (strcmp(type, "blob") == 0) {
        return FK_BLOB;
    }
    if (strcmp(type, "stops") == 0) {
        return FK_STOPS;
    }
    if (strcmp(type, "none") == 0) {
        return FK_NONE;
    }
    return FK_UNKNOWN;
}

static bool is_scalar_kind(field_kind_t kind) {
    return kind == FK_U8 || kind == FK_I16 || kind == FK_U16 || kind == FK_U32 ||
           kind == FK_I32;
}

static bool is_tail_kind(field_kind_t kind) {
    return kind == FK_BLOB || kind == FK_STOPS;
}

/* A scalar row carries the tail length iff it precedes a tail row and is
 * named len, n or count (text.len, res_chunk.n, font_face.n, gradient count).
 * Names are generated data; matching them here is the generic rule, not a
 * per-op special case — any future op using the same convention just works. */
static bool is_length_name(const char *name) {
    return strcmp(name, "len") == 0 || strcmp(name, "n") == 0 ||
           strcmp(name, "count") == 0;
}

static unsigned kind_bytes(field_kind_t kind) {
    switch (kind) {
    case FK_U8:
        return 1U;
    case FK_I16:
    case FK_U16:
        return 2U;
    case FK_U32:
    case FK_I32:
        return 4U;
    default:
        return 0U;
    }
}

static bool kind_signed(field_kind_t kind) {
    return kind == FK_I16 || kind == FK_I32;
}

static int64_t kind_min(field_kind_t kind) {
    switch (kind) {
    case FK_I16:
        return -32768LL;
    case FK_I32:
        return -2147483648LL;
    case FK_U8:
    case FK_U16:
    case FK_U32:
        return 0LL;
    default:
        return 0LL;
    }
}

static int64_t kind_max(field_kind_t kind) {
    switch (kind) {
    case FK_U8:
        return 255LL;
    case FK_I16:
        return 32767LL;
    case FK_U16:
        return 65535LL;
    case FK_U32:
        return 4294967295LL;
    case FK_I32:
        return 2147483647LL;
    default:
        return 0LL;
    }
}

/* ---- lookup --------------------------------------------------------------- */
static const gfx_op_desc_t *find_op(uint8_t opcode) {
    size_t i;

    for (i = 0; i < GFX_OP_COUNT; ++i) {
        if (kOpTable[i].opcode == opcode) {
            return &kOpTable[i];
        }
    }
    return NULL;
}

/*
 * Plan of one op's wire layout, derived from the schema. Computed by
 * plan_op(); the encode and decode walks both consume it, so the two can
 * never disagree about which row is the length or where the tail starts.
 */
typedef struct {
    const gfx_op_desc_t *op; /* NULL when the opcode is not in the table */
    size_t scalar_rows;      /* number of u8/i16/u16/u32/i32 rows */
    size_t fixed_bytes;      /* sum of scalar row widths */
    bool has_tail;
    field_kind_t tail_kind;  /* FK_BLOB or FK_STOPS */
    size_t length_at;        /* field-table index of the len/n/count row, or */
    size_t no_length;        /* GFX_FIELD_COUNT when no length row precedes */
    field_kind_t length_kind; /* FK_U8/FK_U16 of the length row, if any */
    size_t tail_count;       /* how many tail rows (must be <= 1) */
    size_t row_count;        /* field rows belonging to this op */
    bool viable;             /* false when the schema itself is unusable */
} op_plan_t;

static op_plan_t plan_op(uint8_t opcode) {
    op_plan_t plan;
    size_t i;
    size_t last_length = GFX_FIELD_COUNT;
    field_kind_t last_length_kind = FK_UNKNOWN;
    const char *want = NULL;

    memset(&plan, 0, sizeof plan);
    plan.no_length = GFX_FIELD_COUNT;
    plan.length_at = GFX_FIELD_COUNT;
    plan.op = find_op(opcode);
    if (plan.op == NULL) {
        return plan;
    }
    want = plan.op->op;

    for (i = 0; i < GFX_FIELD_COUNT; ++i) {
        const gfx_field_desc_t *row = &kFieldTable[i];
        field_kind_t kind;

        if (strcmp(row->op, want) != 0) {
            continue;
        }
        plan.row_count++;
        kind = classify(row->type);
        if (is_scalar_kind(kind)) {
            plan.scalar_rows++;
            plan.fixed_bytes += kind_bytes(kind);
            if (is_length_name(row->name)) {
                last_length = i;
                last_length_kind = kind;
            }
        } else if (is_tail_kind(kind)) {
            plan.has_tail = true;
            plan.tail_kind = kind;
            plan.tail_count++;
            plan.length_at = last_length;
            plan.length_kind = last_length_kind;
        } else if (kind == FK_NONE) {
            /* Empty-op marker: contributes no bytes. */
        } else {
            /* A field type the codec does not understand: refuse loudly
             * rather than mis-encode. Regenerating after a table change that
             * introduces a new type fails here until the walk learns it. */
            plan.viable = false;
            return plan;
        }
    }
    if (plan.tail_count > 1) {
        plan.viable = false;
        return plan;
    }
    plan.viable = true;
    return plan;
}

/* ---- buffer primitives (encode side: bounds pre-reserved, like kdp) -------- */
static bool reserve(gfx_codec_t *codec, size_t bytes) {
    if (codec == NULL) {
        return false;
    }
    if (codec->overflow) {
        return false;
    }
    if (bytes > codec->capacity - codec->length) {
        codec->overflow = true;
        return false;
    }
    return true;
}

static void put_u8(gfx_codec_t *codec, uint8_t value) {
    codec->buffer[codec->length++] = value;
}

static void put_le(gfx_codec_t *codec, uint64_t value, unsigned bytes) {
    unsigned i;

    for (i = 0; i < bytes; ++i) {
        put_u8(codec, (uint8_t)((value >> (8U * i)) & 0xFFU));
    }
}

static void put_bytes(gfx_codec_t *codec, const uint8_t *data, size_t length) {
    size_t i;

    for (i = 0; i < length; ++i) {
        put_u8(codec, data[i]);
    }
}

void gfx_codec_init(gfx_codec_t *codec, uint8_t *buffer, size_t capacity) {
    if (codec == NULL) {
        return;
    }
    codec->buffer = buffer;
    codec->capacity = (buffer == NULL) ? 0U : capacity;
    codec->length = 0U;
    codec->overflow = (codec->capacity == 0U);
}

void gfx_codec_reset(gfx_codec_t *codec) {
    if (codec == NULL) {
        return;
    }
    codec->length = 0U;
    codec->overflow = (codec->capacity == 0U);
}

bool gfx_codec_ok(const gfx_codec_t *codec) {
    return (codec != NULL) && !codec->overflow;
}

size_t gfx_codec_length(const gfx_codec_t *codec) {
    return (codec == NULL) ? 0U : codec->length;
}

uint16_t gfx_crc16(const uint8_t *data, size_t length) {
    uint16_t crc = 0x0000U;

    if (data == NULL) {
        return crc;
    }
    while (length-- != 0U) {
        unsigned int bit;

        crc ^= *data++;
        for (bit = 0U; bit < 8U; ++bit) {
            crc = (uint16_t)((crc & 1U) ? ((crc >> 1U) ^ 0xA001U) : (crc >> 1U));
        }
    }
    return crc;
}

bool gfx_encode_header(gfx_codec_t *codec, uint8_t frame_seq, uint8_t chunk_index,
                       uint8_t chunk_count, uint8_t flags) {
    if (!reserve(codec, GFX_CODEC_HEADER_SIZE)) {
        return false;
    }
    put_u8(codec, (uint8_t)GFX_KDP_VERSION);
    put_u8(codec, frame_seq);
    put_u8(codec, chunk_index);
    put_u8(codec, chunk_count);
    put_u8(codec, flags);
    put_u8(codec, 0U); /* reserved */
    return true;
}

/* Length the tail contributes, and the value the length row carries. */
static size_t derive_tail(const op_plan_t *plan, size_t blob_len, uint64_t *len_value) {
    uint64_t cap;

    if (plan->tail_kind == FK_STOPS) {
        uint64_t count = (uint64_t)(blob_len / GFX_CODEC_STOP_BYTES);
        if (count > 255U) {
            count = 255U;
        }
        *len_value = count;
        return (size_t)(count * GFX_CODEC_STOP_BYTES);
    }
    /* FK_BLOB with a length row: clamp to the row's field type. */
    cap = (plan->length_kind == FK_U8) ? 255U : 65535U;
    if ((uint64_t)blob_len > cap) {
        *len_value = cap;
        return (size_t)cap;
    }
    *len_value = (uint64_t)blob_len;
    return blob_len;
}

bool gfx_encode_op(gfx_codec_t *codec, uint8_t opcode, const int64_t *scalars,
                   size_t nscalars, const uint8_t *blob, size_t blob_len) {
    op_plan_t plan;
    size_t total;
    size_t tail_bytes = 0U;
    uint64_t len_value = 0U;
    bool is_ext;
    size_t si = 0U;
    size_t i;
    const char *want;

    if (codec == NULL) {
        return false;
    }
    plan = plan_op(opcode);
    if (plan.op == NULL || !plan.viable || plan.row_count == 0U) {
        /* Unknown opcode, unusable schema, or an op with no wire rows at all
         * (log_i32): refuse via the sticky flag, like kdp_encode_extension
         * refuses out-of-range opcodes. */
        codec->overflow = true;
        return false;
    }
    if (nscalars != plan.scalar_rows || (nscalars != 0U && scalars == NULL)) {
        codec->overflow = true;
        return false;
    }
    if (plan.has_tail) {
        if (plan.length_at != plan.no_length) {
            tail_bytes = derive_tail(&plan, blob_len, &len_value);
        } else {
            /* Fixed tail (transform.matrix36): the caller must supply it
             * whole; anything else is a caller bug, refused, not truncated. */
            if (blob_len != GFX_CODEC_TRANSFORM_MATRIX_BYTES) {
                codec->overflow = true;
                return false;
            }
            tail_bytes = blob_len;
        }
        if (tail_bytes != 0U && blob == NULL) {
            codec->overflow = true;
            return false;
        }
    } else if (blob_len != 0U) {
        codec->overflow = true;
        return false;
    }

    is_ext = opcode >= (uint8_t)GFX_CODEC_EXTENSION_FIRST;
    total = 1U + (is_ext ? 1U : 0U) + plan.fixed_bytes + tail_bytes;
    if (is_ext && total - 2U > 255U) {
        /* Extension payloads are u8-prefixed; refusing rather than truncating
         * mirrors kdp_encode_extension. */
        codec->overflow = true;
        return false;
    }
    if (!reserve(codec, total)) {
        return false;
    }

    put_u8(codec, opcode);
    if (is_ext) {
        put_u8(codec, (uint8_t)(total - 2U));
    }
    want = plan.op->op;
    for (i = 0; i < GFX_FIELD_COUNT; ++i) {
        const gfx_field_desc_t *row = &kFieldTable[i];
        field_kind_t kind;
        int64_t value;

        if (strcmp(row->op, want) != 0) {
            continue;
        }
        kind = classify(row->type);
        if (is_tail_kind(kind)) {
            put_bytes(codec, blob, tail_bytes);
        } else if (is_scalar_kind(kind)) {
            if (i == plan.length_at) {
                value = (int64_t)len_value;
            } else {
                value = scalars[si];
            }
            si++;
            if (value < kind_min(kind) || value > kind_max(kind)) {
                /* Range failure after bytes are already emitted: poison the
                 * frame rather than emit a truncated field. The length check
                 * above guarantees the poisoned bytes stay in-bounds. */
                codec->overflow = true;
                return false;
            }
            put_le(codec, (uint64_t)value, kind_bytes(kind));
        }
        /* FK_NONE contributes nothing. */
    }
    return true;
}

bool gfx_encode_end_frame(gfx_codec_t *codec) {
    uint16_t crc;
    int64_t scalar;

    if (codec == NULL) {
        return false;
    }
    crc = gfx_crc16(codec->buffer, codec->length);
    scalar = (int64_t)crc;
    return gfx_encode_op(codec, 0x00U, &scalar, 1U, NULL, 0U);
}

bool gfx_decode_header(const uint8_t **cursor, size_t *remaining,
                       gfx_chunk_header_t *out) {
    const uint8_t *at;

    if (cursor == NULL || *cursor == NULL || remaining == NULL || out == NULL ||
        *remaining < GFX_CODEC_HEADER_SIZE) {
        return false;
    }
    at = *cursor;
    if (at[0] != (uint8_t)GFX_KDP_VERSION) {
        return false;
    }
    out->version = at[0];
    out->frame_seq = at[1];
    out->chunk_index = at[2];
    out->chunk_count = at[3];
    out->flags = at[4];
    out->reserved = at[5];
    *cursor = at + GFX_CODEC_HEADER_SIZE;
    *remaining -= GFX_CODEC_HEADER_SIZE;
    return true;
}

static int64_t sign_extend(uint64_t value, unsigned bytes) {
    unsigned bits = bytes * 8U;

    if (bits < 64U && ((value >> (bits - 1U)) & 1U) != 0U) {
        value |= ~(((uint64_t)1 << bits) - 1U);
    }
    return (int64_t)value;
}

bool gfx_decode_op(const uint8_t **cursor, size_t *remaining, gfx_op_t *out) {
    op_plan_t plan;
    const uint8_t *at;
    size_t left;
    uint8_t opcode;
    const uint8_t *payload;
    size_t payload_len;
    size_t consumed;
    size_t si = 0U;
    size_t i;
    const char *want;
    uint64_t len_value = 0U;
    const uint8_t *tail_at = NULL;
    size_t tail_bytes = 0U;
    bool fixed_tail = false;

    if (cursor == NULL || *cursor == NULL || remaining == NULL || out == NULL ||
        *remaining < 1U) {
        return false;
    }
    at = *cursor;
    left = *remaining;
    opcode = at[0];

    plan = plan_op(opcode);
    if (plan.op == NULL || !plan.viable || plan.row_count == 0U) {
        /* No schema. Extension opcodes (>= 0xC0) skip blind via their length
         * byte — the KDP forward-compatibility rule. Anything else is a
         * corrupt stream: fail with the cursor untouched. */
        size_t skip;

        if (opcode < (uint8_t)GFX_CODEC_EXTENSION_FIRST || left < 2U) {
            return false;
        }
        skip = 2U + (size_t)at[1];
        if (skip > left) {
            return false;
        }
        memset(out, 0, sizeof *out);
        out->opcode = opcode;
        out->unknown_extension = true;
        out->blob = (at[1] != 0U) ? &at[2] : NULL;
        out->blob_len = (size_t)at[1];
        *cursor = at + skip;
        *remaining = left - skip;
        return true;
    }

    /* Known op: the payload is everything after the opcode, or the
     * length-delimited run for extension ops. */
    if (opcode >= (uint8_t)GFX_CODEC_EXTENSION_FIRST) {
        size_t need;

        if (left < 2U) {
            return false;
        }
        payload = &at[2];
        payload_len = (size_t)at[1];
        need = 2U + payload_len;
        if (need > left) {
            return false;
        }
    } else {
        payload = &at[1];
        payload_len = left - 1U; /* upper bound; the walk pins the exact size */
    }

    memset(out, 0, sizeof *out);
    out->opcode = opcode;
    want = plan.op->op;
    consumed = 0U;

    /* Pass 1: read the scalar prefix; the length row (if any) fixes the tail. */
    for (i = 0; i < GFX_FIELD_COUNT; ++i) {
        const gfx_field_desc_t *row = &kFieldTable[i];
        field_kind_t kind;
        unsigned bytes;
        uint64_t value = 0U;
        unsigned b;

        if (strcmp(row->op, want) != 0) {
            continue;
        }
        kind = classify(row->type);
        if (is_tail_kind(kind)) {
            if (plan.length_at != plan.no_length) {
                tail_bytes = (size_t)len_value;
                if (kind == FK_STOPS) {
                    tail_bytes *= GFX_CODEC_STOP_BYTES;
                }
            } else {
                fixed_tail = true;
                tail_bytes = GFX_CODEC_TRANSFORM_MATRIX_BYTES;
            }
            tail_at = payload + consumed;
            if (tail_bytes > payload_len - consumed) {
                return false;
            }
            consumed += tail_bytes;
        } else if (is_scalar_kind(kind)) {
            bytes = kind_bytes(kind);
            if (bytes > payload_len - consumed) {
                return false;
            }
            for (b = 0; b < bytes; ++b) {
                value |= ((uint64_t)payload[consumed + b]) << (8U * b);
            }
            consumed += bytes;
            if (si >= GFX_CODEC_MAX_SCALARS) {
                return false;
            }
            out->scalars[si++] =
                kind_signed(kind) ? sign_extend(value, bytes) : (int64_t)value;
            if (i == plan.length_at) {
                len_value = value;
            }
        }
        /* FK_NONE contributes nothing. */
    }
    out->nscalars = si;
    if (fixed_tail && tail_bytes != GFX_CODEC_TRANSFORM_MATRIX_BYTES) {
        return false;
    }
    if (opcode >= (uint8_t)GFX_CODEC_EXTENSION_FIRST) {
        /* Extension payloads are exactly delimited: trailing bytes mean a
         * schema/wire mismatch, so fail rather than guess. */
        if (consumed != payload_len) {
            return false;
        }
        *cursor = at + 2U + payload_len;
        *remaining = left - (2U + payload_len);
    } else {
        *cursor = at + 1U + consumed;
        *remaining = left - (1U + consumed);
    }
    out->blob = (tail_bytes != 0U) ? tail_at : NULL;
    out->blob_len = tail_bytes;
    return true;
}

/* ---- introspection -------------------------------------------------------- */
size_t gfx_op_count(void) {
    return GFX_OP_COUNT;
}

bool gfx_op_info(size_t index, uint8_t *opcode_out, const char **name_out) {
    if (index >= GFX_OP_COUNT) {
        return false;
    }
    if (opcode_out != NULL) {
        *opcode_out = kOpTable[index].opcode;
    }
    if (name_out != NULL) {
        *name_out = kOpTable[index].op;
    }
    return true;
}

size_t gfx_op_field_count(uint8_t opcode) {
    op_plan_t plan = plan_op(opcode);
    size_t count = 0U;
    size_t i;

    if (plan.op == NULL) {
        return 0U;
    }
    for (i = 0; i < GFX_FIELD_COUNT; ++i) {
        if (strcmp(kFieldTable[i].op, plan.op->op) == 0) {
            count++;
        }
    }
    return count;
}

bool gfx_op_field_info(uint8_t opcode, size_t field_index, const char **type_out,
                       const char **name_out, unsigned *bytes_out,
                       unsigned *signed_out) {
    op_plan_t plan = plan_op(opcode);
    size_t seen = 0U;
    size_t i;

    if (plan.op == NULL) {
        return false;
    }
    for (i = 0; i < GFX_FIELD_COUNT; ++i) {
        const gfx_field_desc_t *row = &kFieldTable[i];

        if (strcmp(row->op, plan.op->op) != 0) {
            continue;
        }
        if (seen == field_index) {
            if (type_out != NULL) {
                *type_out = row->type;
            }
            if (name_out != NULL) {
                *name_out = row->name;
            }
            if (bytes_out != NULL) {
                *bytes_out = row->bytes;
            }
            if (signed_out != NULL) {
                *signed_out = row->is_signed;
            }
            return true;
        }
        seen++;
    }
    return false;
}
