#!/usr/bin/env python3
"""generate - emit src/screens/generated/pages.h from src/screens/pages.json.

THE ONE AUTHORITY for "what a screen IS" is docs/SCREEN.md. This file is its
"why generated, not hand-written" paragraph, executable:

  * the table must be COMPLETE (every LK_SCREEN_* id has exactly one row) and
    INDEX-CORRECT (row id == its LK_SCREEN_* value, which is wire-visible), so
    it is generated from one declaration instead of maintained as a switch in
    five layer functions;
  * the committed header is verified by `--check`, the same pattern
    gyrfalcon's tools/genops/genops.py --check uses for the op table: the
    artefact is regenerated in memory and compared with what is committed, so
    an edited declaration that was not regenerated is a RED BUILD rather than
    a silent divergence between what a screen declares and what it draws;
  * scripts/gate.sh runs the --check as a step. A --check that can print
    "skipping" and exit 0 is not a gate, so this one has no skip path: a
    missing declaration, a missing enum, an unknown hook name, a duplicate id
    and a missing screen id are all failures, not warnings.

STEP 1 AND THE DECLARATION HALF OF STEP 3 (docs/SCREEN.md). The declaration is a
file because the page bodies have not moved into screens/<name>/page.c yet - that
pure move is one screen per change. Until then the table's job is the one step 1
names: the five hooks point at the functions that ALREADY exist (home_ring_face,
lk_browse_draw, ...) and the layer functions read the table instead of switching
on c->screen. No pixel may move, so nothing here invents a hook or a value a
screen does not already have.

`caps`, `arc` and `param` are DECLARED AND NOT OBEYED. Nothing reads them: no
predicate exists, lk_layer_ind still paints its volume default and input.c still
switches on c->screen, so every committed frame is byte-identical to the commit
before them. They are here because a capability has exactly one place to be
written down (docs/SCREEN.md, 'the interface, one struct'), and writing it down
before anything obeys it is what makes the next change a wiring change instead of
a fourth answer. The pixel move step 3 owes - the four phantom volume arcs,
queue.json's leafos.phantom-volume-arc - has NOT happened here.

A cap is a CAPABILITY, never a screen test. PLAYLIST and HISTORY carry an
identical (caps, arc, param) triple and are two different screens, which is the
property that makes these flags a description of what a screen does rather than
its id under another name.

Generate:  python3 src/screens/generate.py
Verify:    python3 src/screens/generate.py --check

No third-party imports. Python 3.8+, stdlib only.
"""

import argparse
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
DECL = os.path.join(HERE, "pages.json")
OUTDIR = os.path.join(HERE, "generated")
OUT = os.path.join(OUTDIR, "pages.h")
CORE_HEADER = os.path.join(ROOT, "include", "leafos", "leafos_core.h")

# The hook slots of docs/SCREEN.md's lk_screen_page, in the doc's order. A row
# may fill any subset; a hook it does not fill is a pass the screen does not
# have (a NULL in the table, never a stub that draws nothing).
#
# `draw` IS THE WHOLE-FRAME PASS and it is FIRST because it REPLACES the five
# below on a page that has one: a page whose row names `draw` draws its entire
# picture in one function (HOME, the first and for now only one), so the layout
# calls it instead of the five passes and the page sequences the chrome it uses
# in its own order. A row that names `draw` names nothing else; a row that
# names none of the six is a screen that draws no face of its own. The tuple is
# the WHITELIST the declaration is validated against and the ORDER the struct
# and its rows are emitted in, so there is one list and no second spelling of
# "which hooks exist" to drift.
HOOKS = ("draw", "gfx", "menu", "ctrl", "text", "ind")

# THE READBACK SLOT, and why it is not one of HOOKS. The five above are DRAWING
# passes (`void (*)(lk_core *)`): the layout calls them and paints what they
# paint. `cursor` is the page's own cursor READBACK (`int32_t (*)(const
# lk_core *)`): the layout calls it and gets an answer, which is the shape
# docs/SCREEN.md, 'The cursor', asks for - the page owns the readback of its own
# cursor. It is REQUIRED on every row (see load()) because every screen answers
# lk_selection() today: a row that omitted it would be a screen whose shared
# readback silently fell back to the legacy field.
READBACK = "cursor"

# What that slot's C type is, restated for the generated comment so the header
# and this file cannot disagree about the signature.
READBACK_TYPE = "int32_t (*)(const lk_core *)"

# Which LAYER draws a page's face, and so which layer enable bit owns its
# controls. Two values because the tree has two such layers today: the gfx
# layer (slot 0, PLAYING's CD/cover face) and the menu layer (slot 2, the ring,
# the grid, the two lists and the one centre composer).
FACES = {"menu": "LK_PAGE_FACE_MENU", "gfx": "LK_PAGE_FACE_GFX"}

# The capability flags of docs/SCREEN.md, 'the interface, one struct', in the
# doc's order. The ORDER IS THE BIT ORDER, so a ninth capability takes the eighth
# bit and no committed row is renumbered: the value is a property of the row, not
# a sequence number a list re-sorts.
CAPS = {
    "medallion": "LK_CAP_MEDALLION",
    "wedges": "LK_CAP_WEDGES",
    "cover": "LK_CAP_COVER",
    "list": "LK_CAP_LIST",
    "bezel": "LK_CAP_BEZEL",
}

# Which parameter the status arc shows, and which one the wheel drives. Two
# declarations because they answer two questions: the list screens' wheel steps a
# CURSOR, and a cursor has no arc - the rows under the finger ARE the position
# display - so `param = cursor, arc = none` is a legal row and is the reason the
# two are not one field.
ARCS = {"none": "LK_ARC_NONE", "volume": "LK_ARC_VOLUME", "seek": "LK_ARC_SEEK"}
PARAMS = {
    "none": "LK_PARAM_NONE",
    "volume": "LK_PARAM_VOLUME",
    "seek": "LK_PARAM_SEEK",
    "cursor": "LK_PARAM_CURSOR",
}
# The capability half of the struct is `uint16_t caps`, and a flag word that a
# 17th capability overflows is a silent truncation: refuse the list instead.
CAP_BITS_MAX = 16

IDENT = re.compile(r"[A-Za-z_][A-Za-z0-9_]*\Z")
# A row of the lk_screen_id enum. The trailing token is NOT anchored on a
# comma: LK_SCREEN_COUNT is the enum's last row and carries none, and an alias
# row carries a trailing comment.
SCREEN_ENUM = re.compile(r"^\s*(LK_SCREEN_[A-Z0-9_]+)\s*=\s*(\d+)\b")

BANNER = (
    "/* GENERATED by src/screens/generate.py from src/screens/pages.json"
    " - DO NOT EDIT.\n"
    " * Regenerate: python3 src/screens/generate.py\n"
    " * The gate verifies: python3 src/screens/generate.py --check"
    " (scripts/gate.sh)\n"
    " */\n"
)


def die(message):
    sys.stderr.write("generate: %s\n" % message)
    raise SystemExit(1)


def read_screen_enum():
    """The LK_SCREEN_* ids and their values, read from the core header.

    The enum is the WIRE (input_state, the wasm exports), so it is frozen and
    the declaration maps a screen onto an existing value - this function is
    what makes "refuses a screen whose id has no enum value" a check and not a
    sentence. Count is separate: it is the row total, not a row.
    """
    try:
        with open(CORE_HEADER, "r", encoding="utf-8") as handle:
            text = handle.read()
    except OSError as exc:
        die("cannot read %s (%s)" % (CORE_HEADER, exc))
    ids = {}
    count = None
    for line in text.splitlines():
        match = SCREEN_ENUM.match(line)
        if match is None:
            continue
        name, value = match.group(1), int(match.group(2))
        if name == "LK_SCREEN_COUNT":
            count = value
            continue
        # An alias (LK_SCREEN_NOWPLAY = 2) is the SAME screen, not a second
        # row: the first name that owns a value is the canonical one.
        ids.setdefault(value, name)
    if count is None:
        die("%s declares no LK_SCREEN_COUNT; the table cannot know its size"
            % CORE_HEADER)
    if not ids:
        die("%s declares no LK_SCREEN_* ids; the table has nothing to index"
            % CORE_HEADER)
    return ids, count


def load():
    """The declaration, validated. Every refusal here is a real failure mode."""
    if len(CAPS) > CAP_BITS_MAX:
        die("%d capability flags do not fit `uint16_t caps` (%d bits)"
            % (len(CAPS), CAP_BITS_MAX))
    try:
        with open(DECL, "r", encoding="utf-8") as handle:
            doc = json.load(handle)
    except OSError as exc:
        die("cannot read the declaration %s (%s)" % (DECL, exc))
    except ValueError as exc:
        die("%s is not valid JSON (%s)" % (DECL, exc))

    pages = doc.get("pages")
    if not isinstance(pages, list) or not pages:
        die("%s carries no `pages` list; the table would be empty" % DECL)

    ids, count = read_screen_enum()
    rows = []
    seen_id = {}
    seen_dir = {}
    for page in pages:
        if not isinstance(page, dict):
            die("a `pages` entry is not an object")
        screen_id = page.get("id")
        if screen_id not in ids.values():
            die("%r names no LK_SCREEN_* value in %s; an id that the enum does"
                " not have cannot be a row" % (screen_id, os.path.basename(CORE_HEADER)))
        value = None
        for known_value, known_name in ids.items():
            if known_name == screen_id:
                value = known_value
        if value in seen_id:
            die("%r is declared twice (rows %d and the duplicate)"
                % (screen_id, seen_id[value]))
        seen_id[value] = value

        directory = page.get("dir")
        if not isinstance(directory, str) or IDENT.match(directory) is None:
            die("%r: `dir` must be a directory stem ([a-z0-9_]+), got %r"
                % (screen_id, directory))
        if directory in seen_dir:
            die("directory %r is declared twice" % directory)
        seen_dir[directory] = True

        face = page.get("face")
        if face not in FACES:
            die("%r: `face` must be one of %s, got %r"
                % (screen_id, sorted(FACES), face))

        # `caps` is REQUIRED and may be empty: "this screen has no capability"
        # is a fact a row must be able to state, and a missing key is not the
        # same statement - it is a row nobody finished. Same rule as `face`.
        caps = page.get("caps")
        if not isinstance(caps, list):
            die("%r: `caps` must be a list of capability names (possibly empty),"
                " got %r" % (screen_id, caps))
        seen_cap = {}
        for name in caps:
            if name not in CAPS:
                die("%r: %r is not a capability (the caps are %s)"
                    % (screen_id, name, ", ".join(CAPS)))
            if name in seen_cap:
                die("%r: capability %r is declared twice" % (screen_id, name))
            seen_cap[name] = True

        arc = page.get("arc")
        if arc not in ARCS:
            die("%r: `arc` must be one of %s, got %r"
                % (screen_id, sorted(ARCS), arc))
        param = page.get("param")
        if param not in PARAMS:
            die("%r: `param` must be one of %s, got %r"
                % (screen_id, sorted(PARAMS), param))

        cursor = page.get(READBACK)
        if not isinstance(cursor, str) or IDENT.match(cursor) is None:
            die("%r: `%s` must name the C function that reads this page's own"
                " cursor back (%s), got %r"
                % (screen_id, READBACK, READBACK_TYPE, cursor))

        hooks = {}
        for key in page:
            if key in ("id", "dir", "face", "caps", "arc", "param", READBACK):
                continue
            if key not in HOOKS:
                die("%r: %r is not a hook of lk_screen_page (the hooks are %s)"
                    % (screen_id, key, ", ".join(HOOKS)))
            symbol = page[key]
            if not isinstance(symbol, str) or IDENT.match(symbol) is None:
                die("%r: hook %r must name a C function, got %r"
                    % (screen_id, key, symbol))
            hooks[key] = symbol

        rows.append(
            {
                "id": screen_id,
                "value": value,
                "dir": directory,
                "face": face,
                "caps": [name for name in CAPS if name in seen_cap],
                "arc": arc,
                "param": param,
                "cursor": cursor,
                "hooks": hooks,
            }
        )

    missing = [ids[v] for v in sorted(ids) if v not in seen_id]
    if missing:
        die("the declaration has no row for %s; the table must be COMPLETE or a"
            " screen draws nothing while compiling" % ", ".join(missing))
    extra = [r["id"] for r in rows if r["value"] >= count]
    if extra:
        die("%s is at or past LK_SCREEN_COUNT (%d)" % (", ".join(extra), count))
    if len(rows) != count:
        die("%d row(s) for LK_SCREEN_COUNT %d" % (len(rows), count))

    rows.sort(key=lambda row: row["value"])
    return rows, count


def cap_word(row):
    """The row's `caps` as a C expression: 0, one flag, or an OR of flags."""
    names = row["caps"]
    if not names:
        return "0"
    return " | ".join(CAPS[name] for name in names)


def emit(rows, count):
    out = [BANNER]
    out.append(
        "\n"
        "/* THE SCREEN PAGE TABLE (docs/SCREEN.md step 1). One row per\n"
        " * LK_SCREEN_* id, indexed BY that id: `lk_page(c->screen)` is the\n"
        " * whole of the dispatch decision src/layers.c used to take with a\n"
        " * chain of comparisons, so a seventh screen is a row in\n"
        " * src/screens/pages.json and no edit to a layer function.\n"
        " *\n"
        " * Included by the TU that dispatches (src/layers.c); the table is a\n"
        " * static local of the accessor so a TU that includes the header\n"
        " * without dispatching costs neither a symbol nor a warning.\n"
        " */\n"
        "\n"
        "#ifndef LEAFOS_SCREENS_GENERATED_PAGES_H\n"
        "#define LEAFOS_SCREENS_GENERATED_PAGES_H\n"
        "\n"
        '#include "leafos_core.h"\n'
        "\n"
        "/* Which layer draws a page's face, and therefore which layer's\n"
        " * visibility flag owns its controls. The flags themselves stay in\n"
        " * lk_core (src/layers.c): a row says which one, never whether it is\n"
        " * on. */\n"
        "typedef enum {\n"
        "  LK_PAGE_FACE_MENU = 0, /* the menu layer: ring, grid, lists, centre */\n"
        "  LK_PAGE_FACE_GFX = 1   /* the gfx layer: the CD/cover face */\n"
        "} lk_page_face;\n"
        "\n"
        "/* CAPABILITY FLAGS (docs/SCREEN.md, 'the interface, one struct').\n"
        " * A flag is an answer to a question a layer asks about the panel, so it\n"
        " * is never a screen test: PLAYLIST and HISTORY carry the same flags\n"
        " * and are two different screens. Their bit order is the doc's order,\n"
        " * so a new capability takes the next bit instead of renumbering the\n"
        " * word.\n"
        " *\n"
        " * NOTHING READS THESE YET. They are declared here and obeyed in the\n"
        " * change that adds the predicates (docs/SCREEN.md, 'the migration'):\n"
        " * until then lk_layer_ind paints its volume default and input.c\n"
        " * switches on c->screen, so every committed frame is unchanged.\n"
        " */\n"
        "typedef enum {\n"
        "  LK_CAP_MEDALLION = 1 << 0, /* the centred medallion is drawn */\n"
        "  LK_CAP_WEDGES = 1 << 1,    /* the wedge band is a DRAWN control */\n"
        "  LK_CAP_COVER = 1 << 2,     /* release art is shown 1:1 */\n"
        "  LK_CAP_LIST = 1 << 3,      /* a scrolling list: the wheel steps rows */\n"
        "  LK_CAP_BEZEL = 1 << 4      /* the back bar is drawn */\n"
        "} lk_screen_cap;\n"
        "\n"
        "/* LK_ARC_* - which parameter the status band's arc shows. NONE is a\n"
        " * value and not a default: the arc that four screens paint today is\n"
        " * this field's absence written as a borrowed value (c->volume). */\n"
        "typedef enum {\n"
        "  LK_ARC_NONE = 0,\n"
        "  LK_ARC_VOLUME = 1,\n"
        "  LK_ARC_SEEK = 2\n"
        "} lk_screen_arc;\n"
        "\n"
        "/* LK_PARAM_* - which parameter the wheel drives. CURSOR is the list and\n"
        " * grid walk (one detent is one row or one cell, not a value on an\n"
        " * arc), and NONE is a screen that claims no wheel at all. */\n"
        "typedef enum {\n"
        "  LK_PARAM_NONE = 0,\n"
        "  LK_PARAM_VOLUME = 1,\n"
        "  LK_PARAM_SEEK = 2,\n"
        "  LK_PARAM_CURSOR = 3\n"
        "} lk_screen_param;\n"
        "\n"
        "/* docs/SCREEN.md, 'the interface, one struct'. `draw` is the\n"
        " * WHOLE-FRAME pass: a page whose row names it draws its entire\n"
        " * picture in one function through the sketch verbs, and the layout\n"
        " * calls it INSTEAD of the five passes below (docs/SCREEN.md, 'the\n"
        " * struct listing'). The five are the LEGACY passes; a NULL hook is a\n"
        " * pass the screen does not have.\n"
        " *\n"
        " * `cursor` is the READBACK and not a sixth pass: it takes the core by\n"
        " * CONST pointer and returns the page's own cursor, because the one int\n"
        " * `c->selection` carries three encodings and the page that writes one is\n"
        " * the only unit that can decode it without a screen switch. It is the\n"
        " * same shape as `menu`/`ctrl` (a slot in this struct, named by a row)\n"
        " * and a different signature because it is asked, not called to draw.\n"
        " * It is REQUIRED on every row.\n"
        " *\n"
        " * `name` is the screen's own name line as a fact (nothing draws it\n"
        " * yet: the name lines are the six copies one change unifies). `ind` is\n"
        " * NULL on every row because the status band belongs to the layout\n"
        " * (screens/layout.c lk_layer_ind) and there is no per-screen indicator\n"
        " * pass. `caps`, `arc` and `param` are declared and NOT OBEYED - see\n"
        " * the flag comment above.\n"
        " */\n"
        "typedef struct lk_screen_page {\n"
        "  const char *name;        /* the screen's own name line; NULL draws none */\n"
        "  uint8_t face;            /* LK_PAGE_FACE_* - which layer draws the face */\n"
        "  uint16_t caps;           /* LK_CAP_* - capability flags, NEVER a screen test */\n"
        "  uint8_t arc;             /* LK_ARC_* - which parameter the status arc shows */\n"
        "  uint8_t param;           /* LK_PARAM_* - which parameter the wheel drives */\n"
        "  void (*draw)(lk_core *); /* the WHOLE frame - replaces the five below */\n"
        "  void (*gfx)(lk_core *);  /* below the scrim */\n"
        "  void (*menu)(lk_core *); /* below the scrim, the menu face */\n"
        "  void (*ctrl)(lk_core *); /* above the scrim */\n"
        "  void (*text)(lk_core *);\n"
        "  void (*ind)(lk_core *);\n"
        "  /* the page's own cursor readback - see the `cursor` paragraph above */\n"
        "  int32_t (*cursor)(const lk_core *c);\n"
        "} lk_screen_page;\n"
        "\n"
    )

    # A _STATIC_ASSERT PER ROW, tying the row's index to its LK_SCREEN_* value.
    # The initializers below are designated, so the compiler already agrees;
    # these name the contract a reader can check, and they are what fails if
    # the enum is ever renumbered under a table nobody regenerated.
    for row in rows:
        out.append(
            '_Static_assert((int)%s == %d,\n'
            '               "pages: row %d is %s (the enum is wire-visible)");\n'
            % (row["id"], row["value"], row["value"], row["id"])
        )
    out.append(
        '_Static_assert((int)LK_SCREEN_COUNT == %d,\n'
        '               "pages: the table has exactly one row per screen id");\n'
        % count
    )

    out.append(
        "\n"
        "/* The table. An id the core does not have is not a row: the resolver\n"
        " * answers NULL for it, which draws nothing - the same frame the old\n"
        " * switch chain drew for an unknown screen. */\n"
        "static inline const lk_screen_page *lk_page(uint8_t id) {\n"
        "  static const lk_screen_page pages[LK_SCREEN_COUNT] = {\n"
    )
    for row in rows:
        out.append(
            '      [%s] =\n'
            "          {\n"
            '              .name = "%s",\n'
            "              .face = %s,\n"
            % (row["id"], row["dir"].upper(), FACES[row["face"]])
        )
        if row["caps"]:
            out.append("              .caps = %s,\n" % cap_word(row))
        else:
            out.append("              .caps = 0, /* no capability on this row"
                       " today */\n")
        out.append(
            "              .arc = %s,\n"
            "              .param = %s,\n"
            % (ARCS[row["arc"]], PARAMS[row["param"]])
        )
        for hook in HOOKS:
            if hook in row["hooks"]:
                out.append("              .%s = %s,\n" % (hook, row["hooks"][hook]))
        out.append("              .cursor = %s,\n" % row["cursor"])
        out.append("          },\n")
    out.append(
        "  };\n"
        "  if (id >= (uint8_t)LK_SCREEN_COUNT)\n"
        "    return 0;\n"
        "  return &pages[id];\n"
        "}\n"
        "\n"
        "#endif /* LEAFOS_SCREENS_GENERATED_PAGES_H */\n"
    )
    return "".join(out)


def main(argv):
    parser = argparse.ArgumentParser(
        add_help=True,
        description="emit src/screens/generated/pages.h from src/screens/pages.json",
    )
    parser.add_argument(
        "--check",
        action="store_true",
        help="regenerate in memory and fail if the committed header differs",
    )
    args = parser.parse_args(argv)

    rows, count = load()
    text = emit(rows, count)

    if args.check:
        try:
            with open(OUT, "r", encoding="utf-8") as handle:
                committed = handle.read()
        except OSError as exc:
            die("cannot read %s (%s); the table was never generated"
                % (OUT, exc))
        if committed != text:
            sys.stderr.write(
                "generate: STALE %s\n"
                "  src/screens/pages.json and the committed header disagree.\n"
                "  The declaration is the authority, so the header is what is wrong:\n"
                "    python3 src/screens/generate.py\n"
                % os.path.relpath(OUT, ROOT)
            )
            raise SystemExit(1)
        sys.stdout.write(
            "generate: %s is current (%d rows, one per LK_SCREEN_* id)\n"
            % (os.path.relpath(OUT, ROOT), count)
        )
        return 0

    if not os.path.isdir(OUTDIR):
        os.makedirs(OUTDIR)
    with open(OUT, "w", encoding="utf-8") as handle:
        handle.write(text)
    sys.stdout.write(
        "generate: wrote %s (%d rows, one per LK_SCREEN_* id)\n"
        % (os.path.relpath(OUT, ROOT), count)
    )
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
