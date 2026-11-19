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


for path in ["src/yuzu/theme/packages/classic/theme.json",
             "tools/theme-manifest-harness/fixtures/studio.json",
             "tools/theme-manifest-harness/fixtures/lounge.json"]:
    expect(True, json.load(open(path)), path)

CASES = json.load(open("tools/theme-manifest-harness/schema_cases.json"))
for case in CASES:
    doc = base(**{layer: {**(UI if layer == "ui" else LIB), "style": style}
                  for layer, style in case["styles"].items()})
    expect(case["valid"], doc, case["name"])

if failures:
    print("schema_check FAILED:", ", ".join(failures))
    sys.exit(1)
print(f"schema_check: {len(CASES) + 3} cases passed")
