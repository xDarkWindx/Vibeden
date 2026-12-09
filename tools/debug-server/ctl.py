#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Thin CLI over tools/debug-server/debug_mcp.py for driving a running emulator without shell-quoting JSON.

Examples:
  python -I tools/debug-server/ctl.py status
  python -I tools/debug-server/ctl.py shot out.png --height 720
  python -I tools/debug-server/ctl.py press A --frames 8 --wait 45
  python -I tools/debug-server/ctl.py seq "A:6,60;Down:6,30;A:6,90"
  python -I tools/debug-server/ctl.py readmem 0x1a000000 64 --out mem.bin
  python -I tools/debug-server/ctl.py log --limit 40 --contains Error
  python -I tools/debug-server/ctl.py quit

Connects to --addr, $EDEN_NX2_DEBUG_SERVER, or 127.0.0.1:6545. Standard library only.
"""

import argparse
import json
import os
import sys
from pathlib import Path

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import debug_mcp  # noqa: E402


def parse_sequence(spec: str) -> list[dict]:
    """Parse 'A:6,60;Down+B:8,30' into input_sequence steps."""
    steps: list[dict] = []
    for part in spec.split(";"):
        part = part.strip()
        if not part:
            continue
        for token in part.split(","):
            token = token.strip()
            if not token:
                continue
            if ":" in token:
                buttons_raw, frames_raw = token.split(":", 1)
                buttons = [b.strip() for b in buttons_raw.split("+") if b.strip()]
                steps.append({"buttons": buttons, "frames": int(frames_raw)})
            else:
                steps.append({"frames": int(token)})
    return steps


def build_parser() -> argparse.ArgumentParser:
    ap = argparse.ArgumentParser(description="CLI client for Vibeden's debug server (debug_mcp.py).")
    ap.add_argument(
        "--addr",
        default=os.environ.get("EDEN_NX2_DEBUG_SERVER", "127.0.0.1:6545"),
        help="Debug server host:port (default: $EDEN_NX2_DEBUG_SERVER or 127.0.0.1:6545)",
    )
    sub = ap.add_subparsers(dest="cmd", required=True)

    p_st = sub.add_parser("status", help="Query emulator status, FPS, presents, and guest_breaks")
    p_st.add_argument("--window", type=int, default=1000, help="FPS window in ms (default: 1000)")

    p_ft = sub.add_parser("frame-times", help="Read recent frame times")
    p_ft.add_argument("--limit", type=int, default=120)

    p_sh = sub.add_parser("shot", help="Capture a screenshot PNG to a file")
    p_sh.add_argument("out", help="Output PNG path")
    p_sh.add_argument("--height", type=int, default=540, help="Target height in pixels (default: 540)")

    p_in = sub.add_parser("press", help="Press one or more comma-separated buttons and wait")
    p_in.add_argument("buttons", help="Comma-separated buttons, e.g. A or Plus or Down,A")
    p_in.add_argument("--frames", type=int, default=8, help="Frames to hold buttons (default: 8)")
    p_in.add_argument("--wait", type=int, default=45, help="Idle frames after release (default: 45)")

    p_seq = sub.add_parser("seq", help="Run a compact button/wait sequence, e.g. 'A:6,60;Down:6,30'")
    p_seq.add_argument("spec", help="Semicolon/comma steps: BUTTON[+BUTTON]:FRAMES or idle FRAMES")

    p_mem = sub.add_parser("readmem", help="Dump guest memory bytes to a file")
    p_mem.add_argument("addr", help="Guest virtual address (hex or decimal)")
    p_mem.add_argument("size", type=int, help="Byte count")
    p_mem.add_argument("--out", required=True, help="Output binary path")

    p_log = sub.add_parser("log", help="Tail live emulator log ring buffer")
    p_log.add_argument("--limit", type=int, default=40)
    p_log.add_argument("--contains", default="")

    p_call = sub.add_parser("call", help="Invoke any raw debug server RPC method with JSON params")
    p_call.add_argument("method", help="RPC method name (e.g. dump_shaders, wait_stable)")
    p_call.add_argument("--params", default="{}", help="JSON object of parameters (default: {})")

    sub.add_parser("quit", help="Stop the running game cleanly")
    return ap


def main(argv: list[str] | None = None) -> int:
    args = build_parser().parse_args(argv)
    emu = debug_mcp.Emulator(args.addr)
    adapter = debug_mcp.Adapter(emu)

    if args.cmd == "status":
        res, _ = adapter.run("status", {"fps_window_ms": args.window})
        print(json.dumps(res, indent=2))
    elif args.cmd == "frame-times":
        res, _ = adapter.run("frame_times", {"limit": args.limit})
        print(json.dumps(res, indent=2))
    elif args.cmd == "shot":
        res, png = adapter.run("screenshot", {"height": args.height})
        out = Path(args.out)
        out.parent.mkdir(parents=True, exist_ok=True)
        if png:
            out.write_bytes(png)
            print(f"SAVED {out} ({len(png)} bytes) info={json.dumps(res)}")
        else:
            print(f"NO PNG: {json.dumps(res)}", file=sys.stderr)
            return 1
    elif args.cmd == "press":
        buttons = [b.strip() for b in args.buttons.split(",") if b.strip()]
        steps = [{"buttons": buttons, "frames": args.frames}]
        if args.wait > 0:
            steps.append({"frames": args.wait})
        res, _ = adapter.run("input_sequence", {"steps": steps})
        print(json.dumps(res))
    elif args.cmd == "seq":
        res, _ = adapter.run("input_sequence", {"steps": parse_sequence(args.spec)})
        print(json.dumps(res))
    elif args.cmd == "readmem":
        res, _ = adapter.run("read_memory", {"address": args.addr, "size": args.size, "as": "hex"})
        data = bytes.fromhex(res["data"])
        out = Path(args.out)
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_bytes(data)
        print(f"SAVED {len(data)} bytes to {out}")
    elif args.cmd == "log":
        params = {"limit": args.limit}
        if args.contains:
            params["contains"] = args.contains
        res, _ = adapter.run("log_tail", params)
        for line in res.get("lines", []):
            print(line)
    elif args.cmd == "call":
        res = emu.call(args.method, json.loads(args.params))
        print(json.dumps(res, indent=2))
    elif args.cmd == "quit":
        res, _ = adapter.run("quit", {})
        print(json.dumps(res))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
