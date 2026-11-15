# docs-check

Keeps the project docs small and findable (`AGENTS.md` 10). Not a harness: it reads the repository and decides nothing
about the emulator.

```bash
python3 -I tools/docs-check/docs_check.py --check
python3 -I tools/docs-check/docs_check.py archive docs/<doc>.md <label> [<label> ...]
python3 -I tools/docs-check/docs_check.py --commits <base>..<head>
python3 -I tools/docs-check/test_docs_check.py
```

- `--check` fails on: a doc above its size budget or a line above its line budget (`budgets.tsv`); a project doc at the
  top of `docs/` with no row in `docs/README.md`; a row of that index whose doc is gone; a doc cited by `src/` or `tools/` that does not exist; a cited section
  label found neither in the doc nor in `docs/history/<doc>-record.md`.
- `archive` moves the named sections to the end of the doc's record, text and labels unchanged. Use it in the commit
  that writes the section replacing them.
- `plan docs/<doc>.md [--apply]` is the bulk rule used on 2026-11-14: dated reports, reviews, requests and readings
  that are not the last two of their item and that the plan, a handoff or the inbox does not point at.
- `--commits` checks the limits of `AGENTS.md` 3 (subject up to 150 characters, body up to 6 lines, trailers apart).
- `--tighten` lowers each size budget above the default to the doc's size: a budget only goes down.
- `budgets.tsv`: one row per path (max KiB, max bytes of a line, first line the line budget applies to); `docs/*.md` is
  the default for a project doc with no row. `inherited.txt`: the docs kept from Eden, which have no budget and no row.

Headings inside a fenced code block are not sections; a fence closes only on the same character (backtick or tilde)
with a run at least as long as the opener's and nothing after it (CommonMark; Docs38-B1).

What it does not see: whether a moved section was still the current truth of its item; prose that repeats another doc;
a section label cited only in prose with no doc path next to it.
