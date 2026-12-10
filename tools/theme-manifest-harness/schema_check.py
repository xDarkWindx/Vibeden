# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Checks docs/config/theme-v1.schema.json against the shipped and fixture manifests and against the
cases a field is meant to accept or refuse. Run from the repository root (run.sh does)."""
import json
import re
import sys

try:
    import jsonschema
except ImportError:
    print("schema_check: python3 jsonschema is missing, the schema was NOT checked")
    sys.exit(0)

schema = json.load(open("docs/config/theme-v1.schema.json"))
validator = jsonschema.Draft202012Validator(schema)


def ok(doc):
    return not list(validator.iter_errors(doc))


def base(**layers):
    doc = {"formatVersion": 1, "id": "t", "name": "T"}
    doc.update(layers)
    return doc


UI = {"layout": {"type": "libraryHost"}}
LIB = {"layout": {"type": "column", "children": [{"type": "collection", "view": "grid"}]}}
failures = []


def expect(passes, doc, label):
    if ok(doc) != passes:
        failures.append(label)


SHIPPED = ["src/yuzu/theme/packages/classic/theme.json",
           "dist/themes/studio/theme.json",
           "dist/themes/lounge/theme.json",
           "dist/themes/emuamp/theme.json",
           "dist/themes/terialemen/theme.json",
           "dist/themes/launcher-demo/theme.json",
           "dist/themes/list-details-demo/theme.json",
           "dist/themes/lichii/theme.json",
           "tools/theme-manifest-harness/fixtures/vitrine.json",
           "tools/theme-manifest-harness/fixtures/painel-jogo.json",
           "tools/theme-manifest-harness/fixtures/pecas-emuamp.json"] + [
    f"src/yuzu/theme/packages/{name}/theme.json"
    for name in ("overlay-padrao", "neon", "flat", "compacto", "vidro")]
for path in SHIPPED:
    expect(True, json.load(open(path)), path)

CASES = json.load(open("tools/theme-manifest-harness/schema_cases.json"))
for case in CASES:
    doc = base(**{layer: {**(UI if layer == "ui" else LIB), "style": style}
                  for layer, style in case["styles"].items()})
    expect(case["valid"], doc, case["name"])

# 4b.3 item 1: details children, the closed text fields and `visible`.
def panel(node):
    return base(library={"layout": {"type": "row", "children": [
        {"type": "collection", "view": "grid"}, node]}})


LAYOUT_CASES = [
    (True, panel({"type": "details"}), "details without children"),
    (True, panel({"type": "details", "gap": 4, "padding": 8, "children": [
        {"type": "image", "sources": ["cover"]}, {"type": "text", "field": "ordinal"},
        {"type": "actions", "items": ["play"], "emphasis": "primary"}]}), "details with children"),
    (False, panel({"type": "details", "children": [{"type": "collection", "view": "grid"}]}),
     "collection inside details"),
    (False, panel({"type": "details", "children": []}), "details with empty children"),
    (True, panel({"type": "text", "field": "fileType"}), "text field fileType"),
    (False, panel({"type": "text", "field": "studio"}), "text field studio"),
    # 8.16: the six local metadata texts.
    *[(True, panel({"type": "text", "field": field}), "text field " + field)
      for field in ("developer", "publisher", "genre", "releaseDate", "players", "rating")],
    (True, panel({"type": "details", "visible": False}), "visible false"),
    (False, panel({"type": "details", "visible": "no"}), "visible as text"),
]
for passes, doc, label in LAYOUT_CASES:
    expect(passes, doc, label)

# 6b item 1: the game surface and overlay leaves of the UI layer, and visibleWhen. The schema refuses idle and
# visible false on the game surface itself; an ancestor hiding it is the reader's check (a schema cannot walk up).
def ui_row(*children):
    return base(ui={"layout": {"type": "row", "children": [{"type": "libraryHost", "visibleWhen": "idle"},
                                                            *children]}})


GAME_CASES = [
    (True, ui_row({"type": "gameSurface", "grow": 2, "visibleWhen": "running"}, {"type": "overlay"}),
     "game surface and overlay"),
    (False, ui_row({"type": "gameSurface", "children": []}), "game surface with children"),
    (False, ui_row({"type": "gameSurface", "visibleWhen": "idle"}), "game surface visibleWhen idle"),
    (False, ui_row({"type": "gameSurface", "visible": False}), "game surface visible false"),
    (True, ui_row({"type": "gameSurface", "visible": True, "visibleWhen": "always"}), "game surface always shown"),
    (False, ui_row({"type": "overlay", "view": "grid"}), "overlay with a view"),
    (False, ui_row({"type": "hints", "visibleWhen": "paused"}), "unknown visibleWhen"),
    (False, ui_row({"type": "hints", "visibleWhen": True}), "visibleWhen as boolean"),
]
for passes, doc, label in GAME_CASES:
    expect(passes, doc, label)

# 8.4 item 2: the panel node and panel-toggle items.
PANEL = {"type": "panel", "id": "perf", "title": "PERF", "collapsible": True, "closable": True,
         "frame": {"image": "package:f.png", "slice": [4, 4, 4, 4]},
         "titleBar": {"background": "#102030", "text": "#ffffffcc", "height": 18},
         "children": [{"type": "actions", "items": ["panel-toggle:perf", "fullscreen"]}]}
PANEL_CASES = [
    (True, ui_row(PANEL), "panel with title bar, frame and toggle"),
    (False, ui_row({k: v for k, v in PANEL.items() if k != "id"}), "panel without id"),
    (False, ui_row({**PANEL, "titleBar": {"shadow": 1}}), "unknown title bar key"),
    (False, ui_row({**PANEL, "collapsible": "yes"}), "collapsible as text"),
    (False, ui_row({"type": "actions", "items": ["panel-toggle:Bad"]}), "malformed panel-toggle"),
    (False, ui_row({"type": "actions", "items": ["pause"]}), "unknown emulation command"),
]
for passes, doc, label in PANEL_CASES:
    expect(passes, doc, label)

# 8.20 items 3 and 4: the setting leaf and settings-menu items.
QUICK = {"type": "panel", "id": "quick", "visible": False, "children": [
    {"type": "setting", "key": "video.antialiasing"},
    {"type": "setting", "key": "audio.volume", "look": {"size": 10, "color": "#58ff74"}}]}
SETTING_CASES = [
    (True, ui_row(QUICK, {"type": "actions", "items": ["settings-menu:quick"]}), "settings panel and its menu"),
    (True, ui_row({"type": "setting", "key": "video.vsync"}), "vsync setting (8.22)"),
    (False, ui_row({"type": "setting", "key": "video.unknown"}), "unknown setting key"),
    (False, ui_row({"type": "setting"}), "setting without key"),
    (False, ui_row({"type": "setting", "key": "audio.volume", "look": {"frame": {"image": "package:a.png", "slice": [1, 1, 1, 1]}}}), "setting look with a frame"),
    (False, ui_row({"type": "actions", "items": ["settings-menu:Quick"]}), "malformed settings-menu"),
]
for passes, doc, label in SETTING_CASES:
    expect(passes, doc, label)

# 8.4 items 3 to 5: the status leaf and the host blocks of the overlay.
STATUS_CASES = [
    (True, ui_row({"type": "status", "field": "shaderState", "label": "SHD",
                   "states": {"stall": {"text": "STALL", "color": "#ff0000"}, "cache": {"text": "CACHE {n}"}}}),
     "status light with states"),
    (True, ui_row({"type": "status", "field": "battery"}), "status battery"),
    (False, ui_row({"type": "status", "field": "gpu"}), "unknown status field"),
    (False, ui_row({"type": "status"}), "status without field"),
    (False, ui_row({"type": "status", "field": "shaderState", "states": {"busy": {}}}), "unknown shader state"),
    (False, ui_row({"type": "status", "field": "shaderState", "states": {"idle": {"color": "grey"}}}),
     "state color not hexadecimal"),
]
for passes, doc, label in STATUS_CASES:
    expect(passes, doc, label)

# 8.6 items 1 to 4: looks, the title bar art, the light's images and nativeStatusBar.
FRAME = {"image": "package:art/b.png", "slice": [4, 4, 4, 4]}
SKIN_CASES = [
    (True, ui_row({"type": "actions", "items": ["settings"],
                   "look": {"font": "fonts/a.ttf", "size": 12, "color": "#58ff74", "background": "#000000",
                            "frame": FRAME, "pressedFrame": FRAME, "padding": 2}}),
     "actions look with pressedFrame"),
    (False, ui_row({"type": "actions", "items": ["settings"], "look": {"align": "center"}}), "align on buttons"),
    (True, ui_row({"type": "status", "field": "fps", "look": {"font": "VT323", "frame": FRAME, "align": "right"}}),
     "status look"),
    (False, ui_row({"type": "status", "field": "fps", "look": {"pressedFrame": FRAME}}), "pressedFrame on status"),
    (False, ui_row({"type": "status", "field": "fps", "look": {"align": "justify"}}), "unknown look alignment"),
    (False, ui_row({"type": "status", "field": "fps", "look": {"size": 4}}), "look size below 6"),
    (True, ui_row({**PANEL, "titleBar": {"frame": FRAME, "glyphs": {"collapse": "package:m.png", "close": "package:c.png"},
                                         "look": {"align": "center"}}}), "title bar with art and look"),
    (False, ui_row({**PANEL, "titleBar": {"glyphs": {"minimize": "package:m.png"}}}), "unknown glyph"),
    (False, ui_row({**PANEL, "titleBar": {"glyphs": {"close": "c.png"}}}), "glyph without package:"),
    (True, ui_row({"type": "status", "field": "shaderState", "states": {"idle": {"image": "package:art/led-off.png"}}}),
     "state image"),
    (False, ui_row({"type": "status", "field": "shaderState", "states": {"idle": {"image": "led.png"}}}),
     "state image without package:"),
    (True, ui_row({"type": "actions", "items": ["stop", {"command": "settings", "label": "SETTINGS"}]}),
     "labeled actions item"),
    (False, ui_row({"type": "actions", "items": [{"command": "settings", "label": "x" * 25}]}), "label above 24"),
    (False, ui_row({"type": "actions", "items": [{"command": "pause", "label": "P"}]}), "labeled unknown command"),
    (False, ui_row({"type": "actions", "items": [{"command": "stop"}]}), "item object without label"),
    (True, base(ui={**UI, "nativeStatusBar": False}), "nativeStatusBar false"),
    (False, base(ui={**UI, "nativeStatusBar": "no"}), "nativeStatusBar as text"),
]
for passes, doc, label in SKIN_CASES:
    expect(passes, doc, label)

# 8.8: the launcher pieces of the format (looks on library texts and row fields, ...).
def strip(*fields, **extra):
    return base(library={"layout": {"type": "row", "children": [
        {"type": "collection", "view": "carousel", "rowFields": list(fields), **extra}]}})


LAUNCHER_CASES = [
    (True, panel({"type": "text", "field": "title",
                  "look": {"font": "fonts/Inter-Medium.ttf", "size": 22, "color": "#ececf1", "align": "center"}}),
     "text look"),
    (False, panel({"type": "text", "field": "title", "look": {"frame": FRAME}}), "frame on a text look"),
    (False, panel({"type": "text", "field": "title", "look": {"padding": 2}}), "padding on a text look"),
    (True, panel({"type": "text", "field": "title", "grow": 1, "look": {"align": ["left", "bottom"]}}),
     "text look with a vertical alignment"),
    (False, panel({"type": "text", "field": "title", "look": {"align": ["left", "middle"]}}), "unknown vertical alignment"),
    (False, ui_row({"type": "status", "field": "fps", "look": {"align": ["left", "top"]}}), "vertical alignment on status"),
    (True, strip({"field": "title", "look": {"font": "Inter", "size": 12, "color": "#9a9aa8"}}), "row field look"),
    (False, strip({"field": "title", "look": {"align": "center"}}), "align on a row field look"),
    (False, strip({"field": "title", "look": {"background": "#000000"}}), "background on a row field look"),
    (True, panel({"type": "actions", "items": ["library-variant:grid", {"command": "library-variant:home", "label": "Home"}]}),
     "library-variant items"),
    (False, panel({"type": "actions", "items": ["library-variant:Grid"]}), "malformed library-variant"),
    (False, panel({"type": "actions", "items": ["library-variant:"]}), "empty library-variant"),
    (True, panel({"type": "image", "sources": ["cover"], "radius": 18}), "image radius"),
    (False, panel({"type": "image", "sources": ["cover"], "radius": -1}), "negative image radius"),
    (True, strip({"field": "title"}, artRadius=12), "card art radius"),
    (False, strip({"field": "title"}, artRadius="12"), "card art radius as text"),
    (True, strip({"field": "title"}, cardSize="fit"), "cardSize fit"),
    (True, strip({"field": "title"}, cardSize=72), "cardSize in pixels"),
    (False, strip({"field": "title"}, cardSize="large"), "unknown cardSize word"),
    (False, strip({"field": "title"}, cardSize=8), "cardSize below 32"),
]
for passes, doc, label in LAUNCHER_CASES:
    expect(passes, doc, label)

# 8.18: stars, icon and prefix on a library text; row fields do not take them.
STARS = {"type": "text", "field": "rating", "format": "stars"}
LIST_DETAILS_CASES = [
    (True, panel({**STARS, "count": 10, "glyphs": {"full": "*", "half": "+", "empty": "-"}}), "stars with glyphs"),
    (False, panel({**STARS, "format": "number"}), "unknown text format"),
    (False, panel({**STARS, "glyphs": {"quarter": "x"}}), "unknown glyphs key"),
    (False, panel({**STARS, "glyphs": {"full": ""}}), "empty glyph"),
    (True, panel({"type": "text", "field": "players", "prefix": "Players: ", "icon": "package:icons/p.png"}),
     "text prefix and icon"),
    (False, panel({"type": "text", "field": "players", "icon": "icons/p.png"}), "icon outside package:"),
    (False, strip({"field": "title", "prefix": "x"}), "prefix on a row field"),
    (False, strip({"field": "title", "icon": "package:icons/p.png"}), "icon on a row field"),
    (False, strip({"field": "title", "format": "stars"}), "format on a row field"),
]
for passes, doc, label in LIST_DETAILS_CASES:
    expect(passes, doc, label)

# 5a item 1: option groups and choices may carry a nonempty name.
def named_options(group_name, choice_name):
    group = {"choices": {"a": {} if choice_name is None else {"name": choice_name}}}
    if group_name is not None:
        group["name"] = group_name
    return base(ui={**UI, "options": {"g": group}})


OPTION_CASES = [
    (True, named_options("Colors", "Night"), "named group and choice"),
    (False, named_options("", None), "empty group name"),
    (False, named_options(None, 3), "choice name not a string"),
]
for passes, doc, label in OPTION_CASES:
    expect(passes, doc, label)

# 8.2 item 1: the overlay layer, alone or with the others; closed blocks and anchors.
OVERLAY_CASES = [
    (True, base(overlay={"blocks": ["fps", "graph"]}), "overlay-only package"),
    (True, base(ui=UI, overlay={"blocks": ["vram"], "columns": 2, "anchor": "bottom",
                                "style": {"glow": {"color": "#00ffffaa", "radius": 8}}}), "ui and overlay"),
    (False, base(overlay={"blocks": ["clock"]}), "unknown overlay block"),
    (True, base(overlay={"blocks": ["ram", "ramFree", "cpu", "vramFree"]}), "overlay host blocks (8.4)"),
    (False, base(overlay={"blocks": ["fps", "fps"]}), "repeated overlay block"),
    (False, base(overlay={"anchor": "top"}), "overlay without blocks"),
    (False, base(overlay={"blocks": ["fps"], "anchor": "middle"}), "unknown overlay anchor"),
    (False, base(overlay={"blocks": ["fps"], "style": {"shadow": 1}}), "unknown overlay style key"),
    (False, base(overlay={"blocks": ["fps"], "style": {"glow": {"color": "#ffffff"}}}), "glow without radius"),
    (False, base(overlay={"blocks": ["fps"], "variants": {"v": {"options": {}}}}), "options inside a variant"),
]
for passes, doc, label in OVERLAY_CASES:
    expect(passes, doc, label)

# 5c item 2: an agent reads the schema without the code, so every field says what it is and shows a value.
def property_schemas(node, path="$"):
    """Yields (path, schema) for each field: every entry of a `properties` object and every schema
    that types the values of a map (`additionalProperties`)."""
    if isinstance(node, dict):
        for key, value in node.items():
            if key == "properties" and isinstance(value, dict):
                for name, sub in value.items():
                    if isinstance(sub, dict):
                        yield f"{path}.properties.{name}", sub
            elif key == "additionalProperties" and isinstance(value, dict):
                yield f"{path}.additionalProperties", value
            yield from property_schemas(value, f"{path}.{key}")
    elif isinstance(node, list):
        for index, value in enumerate(node):
            yield from property_schemas(value, f"{path}[{index}]")


def unannotated(doc):
    """Paths of the fields without a nonempty `description` or without a nonempty `examples` list."""
    bad = []
    for path, sub in property_schemas(doc):
        description, examples = sub.get("description"), sub.get("examples")
        if not (isinstance(description, str) and description.strip()):
            bad.append(path + " (description)")
        if not (isinstance(examples, list) and examples):
            bad.append(path + " (examples)")
    return bad


FIELDS = list(property_schemas(schema))
missing = unannotated(schema)
if missing:
    failures.append(f"{len(missing)} fields lack description or examples, first: {missing[0]}")
for path, sub in FIELDS:
    own = jsonschema.Draft202012Validator({"$defs": schema["$defs"], **sub})
    for example in sub.get("examples", []):
        if list(own.iter_errors(example)):
            failures.append(f"example {json.dumps(example)} breaks its own field {path}")

SYNTHETIC = [
    ({"properties": {"a": {"type": "string", "examples": ["x"]}}}, 1, "field without description"),
    ({"properties": {"a": {"type": "string", "description": "A."}}}, 1, "field without examples"),
    ({"properties": {"a": {"type": "string", "description": "A.", "examples": []}}}, 1, "empty examples"),
    ({"properties": {"a": {"description": " ", "examples": ["x"]}}}, 1, "blank description"),
    ({"additionalProperties": {"type": "string"}}, 2, "map value without both"),
    ({"properties": {"a": {"description": "A.", "examples": ["x"]}}}, 0, "annotated field"),
]
for fragment, expected, label in SYNTHETIC:
    if len(unannotated(fragment)) != expected:
        failures.append("annotation check misses: " + label)

# 5c item 3: THEMES.md names every value the schema lists as accepted, so the guide cannot drift from it.
def closed_values(node):
    if isinstance(node, dict):
        if isinstance(node.get("enum"), list):
            yield from (v for v in node["enum"] if isinstance(v, str))
        if isinstance(node.get("const"), str):
            yield node["const"]
        for value in node.values():
            yield from closed_values(value)
    elif isinstance(node, list):
        for value in node:
            yield from closed_values(value)


GUIDE = open("dist/themes/THEMES.md", encoding="utf-8").read()
absent = sorted(v for v in set(closed_values(schema))
                if not re.search(r"(?<![\w-])" + re.escape(v) + r"(?![\w-])", GUIDE))
if absent:
    failures.append("THEMES.md lacks schema values: " + ", ".join(absent))
GUIDE_CHECKS = len(set(closed_values(schema)))

# The three examples of THEMES.md are complete manifests; the schema accepts each one too.
GUIDE_BLOCKS = re.findall(r"^```json\n(.*?)^```", GUIDE, re.S | re.M)
if len(GUIDE_BLOCKS) != 3:
    failures.append(f"THEMES.md has {len(GUIDE_BLOCKS)} json blocks, expected 3")
for index, block in enumerate(GUIDE_BLOCKS):
    try:
        expect(True, json.loads(block), f"THEMES.md example {index + 1} against the schema")
    except ValueError as problem:
        failures.append(f"THEMES.md example {index + 1} is not JSON: {problem}")

if failures:
    print("schema_check FAILED:", ", ".join(failures))
    sys.exit(1)
total = (len(CASES) + len(LAYOUT_CASES) + len(OPTION_CASES) + len(OVERLAY_CASES) + len(PANEL_CASES) + len(STATUS_CASES) + len(SKIN_CASES) + len(LAUNCHER_CASES) + len(SHIPPED) + len(FIELDS) +
         len(SYNTHETIC) + GUIDE_CHECKS + len(GUIDE_BLOCKS))
print(f"schema_check: {total} cases passed ({len(FIELDS)} fields annotated, "
      f"{GUIDE_CHECKS} schema values named in THEMES.md)")
