# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Checks docs/config/theme-v1.schema.json against the shipped and fixture manifests and against the
cases a field is meant to accept or refuse. Run from the repository root (run.sh does)."""
import json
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
           "src/yuzu/theme/packages/studio/theme.json",
           "src/yuzu/theme/packages/lounge/theme.json",
           "tools/theme-manifest-harness/fixtures/vitrine.json"]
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
    (False, panel({"type": "text", "field": "publisher"}), "text field publisher"),
    (True, panel({"type": "details", "visible": False}), "visible false"),
    (False, panel({"type": "details", "visible": "no"}), "visible as text"),
]
for passes, doc, label in LAYOUT_CASES:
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

if failures:
    print("schema_check FAILED:", ", ".join(failures))
    sys.exit(1)
print(f"schema_check: {len(CASES) + len(LAYOUT_CASES) + len(OPTION_CASES) + len(SHIPPED)} cases passed")
