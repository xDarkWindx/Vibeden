#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""MCP server (stdio) for the emulator's in-process debug server (docs/debug-server.md).

Ported from zortos293/lichii, branch nx2, aa891540 (tools/nx2/debug_mcp.py), with the tools left out
of the port removed. Run the emulator with EDEN_NX2_DEBUG_SERVER=127.0.0.1:6545, then register
this script as a stdio MCP server for the agent:
  python -I tools/debug-server/debug_mcp.py [--server 127.0.0.1:6545]
or run one request from a shell:
  python -I tools/debug-server/debug_mcp.py --call '{"method":"screenshot","params":{}}' --out shot.png

Standard library only. Each tool call is forwarded as one JSON line to the emulator, which may
be restarted between calls: the adapter reconnects on demand.
"""

import argparse
import base64
import json
import math
import os
import socket
import sys
import time

PROTOCOL_VERSIONS = ("2025-06-18", "2025-03-26", "2024-11-05")
DEFAULT_SERVER = "127.0.0.1:6545"

BUTTONS = ["A", "B", "X", "Y", "L", "R", "ZL", "ZR", "Plus", "Minus", "Up", "Down", "Left", "Right",
           "StickL", "StickR"]
STICK = {"type": "array", "items": {"type": "number", "minimum": -1, "maximum": 1},
         "minItems": 2, "maxItems": 2, "description": "[x, y], up is +y"}

TOOLS = [
    {
        "name": "status",
        "description": "Game title, program id, build, renderer, paused state, presented frame "
                       "count and fps (measured over fps_window_ms), dump directory, live log "
                       "filter and the EDEN_POLICY and EDEN_BACK_THREAD_STATS the run started with.",
        "inputSchema": {
            "type": "object",
            "properties": {"fps_window_ms": {"type": "integer", "minimum": 0, "maximum": 5000}},
        },
    },
    {
        "name": "frame_times",
        "description": "Guest-present frame intervals over seconds (default 5, max 60): mean, "
                       "fps, percentiles, VSync interval shares (refresh_hz defaults to 60), "
                       "stutters and the last 120 intervals. Reports ring overflow as truncated.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "seconds": {"type": "number", "exclusiveMinimum": 0, "maximum": 60, "default": 5},
                "refresh_hz": {"type": "number", "exclusiveMinimum": 0, "default": 60},
            },
        },
    },
    {
        "name": "screenshot",
        "description": "PNG of the next presented frame (16:9, default 720 lines). Fails when no "
                       "frame is presented within timeout_s (paused or loading).",
        "inputSchema": {
            "type": "object",
            "properties": {
                "height": {"type": "integer", "minimum": 144, "maximum": 2160},
                "save": {"type": "boolean", "description": "Also write it into the dump directory."},
                "timeout_s": {"type": "integer", "minimum": 1, "maximum": 30},
            },
        },
    },
    {
        "name": "log_tail",
        "description": "Log lines kept in memory since the game booted. Without 'after', the newest "
                       "'limit' lines; with 'after' (the 'next' of an earlier call), the lines "
                       "logged since, oldest first. 'contains' keeps lines with that substring.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "after": {"type": "integer", "minimum": 0},
                "limit": {"type": "integer", "minimum": 1, "maximum": 5000},
                "contains": {"type": "string"},
            },
        },
    },
    {
        "name": "log_filter",
        "description": "Replaces the live log filter, e.g. '*:Info HW.GPU:Debug Shader:Debug'. "
                       "Returns the previous one. Lines filtered out are never logged.",
        "inputSchema": {
            "type": "object",
            "properties": {"filter": {"type": "string"}},
            "required": ["filter"],
        },
    },
    {
        "name": "read_memory",
        "description": "Reads up to 64 KiB of the game's guest virtual memory, read only and "
                       "while it runs. 'as' formats it: hex (default), u32, u64 (hex strings) or "
                       "f32. An unmapped page fails with the first unmapped address. Addresses "
                       "are hex strings ('0x8012345000') or numbers.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "address": {"type": ["string", "integer"]},
                "size": {"type": "integer", "minimum": 1, "maximum": 65536},
                "as": {"type": "string", "enum": ["hex", "u32", "u64", "f32"]},
            },
            "required": ["address", "size"],
        },
    },
    {
        "name": "search_memory",
        "description": "Finds a byte pattern (hex pairs in memory order: little endian, so 1.0f "
                       "is '0000803f') in the mapped guest memory of the heap region (default) or "
                       "the whole address space, optionally narrowed by start and end. Returns up "
                       "to max_hits (at most 256) addresses; it stops after budget_ms and then "
                       "returns 'next', the start for the following call.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "pattern": {"type": "string"},
                "start": {"type": ["string", "integer"]},
                "end": {"type": ["string", "integer"]},
                "max_hits": {"type": "integer", "minimum": 1, "maximum": 256},
                "regions": {"type": "string", "enum": ["heap", "all"]},
                "budget_ms": {"type": "integer", "minimum": 1, "maximum": 10000},
            },
            "required": ["pattern"],
        },
    },
    {
        "name": "input",
        "description": "Holds buttons and sticks on player 1 (or the handheld controller) for "
                       "'frames' presented frames from the next present on, then releases; returns "
                       "when done. Buttons are added to the owner's; a given stick replaces the "
                       "owner's. Fails and releases when frames stop (paused or loading) for "
                       "timeout_s (default frames / 20 + 10).",
        "inputSchema": {
            "type": "object",
            "properties": {**{
                "buttons": {"type": "array", "items": {"type": "string", "enum": BUTTONS}},
                "left_stick": STICK,
                "right_stick": STICK,
                "frames": {"type": "integer", "minimum": 1, "maximum": 36000},
            },
                           "timeout_s": {"type": "integer", "minimum": 1, "maximum": 900}},
            "required": ["frames"],
        },
    },
    {
        "name": "input_sequence",
        "description": "Runs input steps back to back, each for exactly its 'frames' presented "
                       "frames, so a camera pan or walk replays identically for an A/B test. A "
                       "step without buttons or sticks leaves the owner's input alone. At most "
                       "1000 steps and 36000 frames.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "steps": {"type": "array", "minItems": 1, "maxItems": 1000,
                          "items": {"type": "object", "properties": {
                "buttons": {"type": "array", "items": {"type": "string", "enum": BUTTONS}},
                "left_stick": STICK,
                "right_stick": STICK,
                "frames": {"type": "integer", "minimum": 1, "maximum": 36000},
            },
                                    "required": ["frames"]}},
                "timeout_s": {"type": "integer", "minimum": 1, "maximum": 900},
            },
            "required": ["steps"],
        },
    },
    {
        "name": "speed_limit",
        "description": "Lifts or restores the emulation speed limit (boot through logos and menus "
                       "unlimited, then restore it before measuring). Returns the previous and "
                       "current state.",
        "inputSchema": {"type": "object", "properties": {"on": {"type": "boolean"}}},
    },
    {
        "name": "wait_stable",
        "description": "Waits until the median frame time of consecutive window_s windows (default "
                       "1) stays inside [min_ms, max_ms] for hold_s seconds (default 5), built on "
                       "frame_times. min_ms is required: a loading screen at a steady 16.7 ms must "
                       "fall below it (Ocarina under the balcony: min_ms 25, max_ms 50). A window "
                       "with fewer than 2 intervals breaks the streak. Fails after timeout_s "
                       "(default 120) with the medians of the last windows, and at once when the "
                       "game broke execution (status guest_breaks: a dead program can keep "
                       "presenting at a steady rate).",
        "inputSchema": {
            "type": "object",
            "properties": {
                "min_ms": {"type": "number", "exclusiveMinimum": 0},
                "max_ms": {"type": "number", "exclusiveMinimum": 0, "default": 1000},
                "hold_s": {"type": "number", "exclusiveMinimum": 0, "maximum": 300, "default": 5},
                "window_s": {"type": "number", "exclusiveMinimum": 0, "maximum": 60, "default": 1},
                "timeout_s": {"type": "integer", "minimum": 1, "maximum": 900, "default": 120},
            },
            "required": ["min_ms"],
        },
    },
    {
        "name": "quit",
        "description": "Stops the emulation the way a game that exits does (no confirmation "
                       "dialog), then waits up to timeout_s (default 30) for the debug server to "
                       "go away, which confirms the stop. The main window stays open: close it "
                       "with CloseMainWindow() (no dialog once no game runs) so vibeden.ps1 run "
                       "saves the log and the report. Fails when nothing listens, when the "
                       "frontend has no exit path, or when the emulator still answers at the "
                       "timeout.",
        "inputSchema": {
            "type": "object",
            "properties": {"timeout_s": {"type": "integer", "minimum": 1, "maximum": 120}},
        },
    },
]

TOOL_NAMES = {tool["name"] for tool in TOOLS}


class EmulatorError(Exception):
    pass


def guest_break_error(status):
    """The error to stop on when the game broke execution (svcBreak: panic, failed assertion), or
    None. A program whose main thread died can keep presenting from another thread, so a steady
    frame rate does not say the game runs. An emulator older than the field answers None."""
    breaks = status.get("guest_breaks")
    if not breaks:
        return None
    return EmulatorError(
        f"the game broke execution {breaks} time(s) (svcBreak; 'Userspace PANIC' or 'Assertion "
        f"failed' in the log): it no longer runs, whatever the frame rate says; the run is not a "
        f"measurement")


class Emulator:
    """One JSON line per request to the debug server, reconnecting when the game restarted."""

    def __init__(self, address):
        host, _, port = address.rpartition(":")
        self.host = host.strip("[]") or "127.0.0.1"
        self.port = int(port)
        self.sock = None
        self.buffer = b""
        self.next_id = 1

    def close(self):
        if self.sock is not None:
            self.sock.close()
        self.sock = None
        self.buffer = b""

    def address(self):
        return f"{self.host}:{self.port}"

    def not_listening_error(self):
        return EmulatorError(
            f"nothing listens on {self.address()}: start the emulator with "
            f"EDEN_NX2_DEBUG_SERVER={self.address()} and boot a game")

    def listening(self):
        """Whether the debug server accepts a connection now (a probe, closed at once)."""
        try:
            socket.create_connection((self.host, self.port), timeout=2).close()
        except ConnectionRefusedError:
            return False
        except socket.timeout:
            # On Windows a connection to a closed localhost port retries its SYN and outlasts the 2 s before the
            # refusal arrives (seen after quit, debug-server.md 4.7); a live server on localhost accepts at once.
            return False
        except OSError as error:
            raise EmulatorError(f"cannot probe {self.address()}: {error}") from error
        return True

    def call(self, method, params, timeout):
        for attempt in (0, 1):
            try:
                if self.sock is None:
                    self.sock = socket.create_connection((self.host, self.port), timeout=5)
                self.sock.settimeout(timeout)
                request_id = self.next_id
                self.next_id += 1
                line = json.dumps({"id": request_id, "method": method, "params": params})
                self.sock.sendall(line.encode() + b"\n")
                while b"\n" not in self.buffer:
                    chunk = self.sock.recv(1 << 20)
                    if not chunk:
                        raise ConnectionResetError("the emulator closed the connection")
                    self.buffer += chunk
                raw, _, self.buffer = self.buffer.partition(b"\n")
                response = json.loads(raw)
                break
            except (ConnectionRefusedError, socket.timeout) as error:
                self.close()
                if isinstance(error, socket.timeout):
                    raise EmulatorError(f"no answer within {timeout} s") from error
                raise self.not_listening_error() from error
            except OSError as error:
                # A stale connection from an earlier boot: reconnect once.
                self.close()
                if attempt == 1:
                    raise EmulatorError(str(error)) from error
        if "error" in response:
            raise EmulatorError(response["error"])
        return response.get("result")


def default_timeout(name, params):
    """The emulator's own timeout_s default, so the adapter waits at least as long."""
    if name == "frame_times":
        return math.ceil(params.get("seconds", 5)) + 1
    if name in ("input", "input_sequence"):
        steps = params.get("steps", []) if name == "input_sequence" else [params]
        return sum(int(step.get("frames", 0)) for step in steps) // 20 + 10
    return 5


def text(value):
    return {"type": "text", "text": value if isinstance(value, str) else json.dumps(value, indent=1)}


class Adapter:
    def __init__(self, emulator):
        self.emulator = emulator

    def run(self, name, arguments):
        """Runs one tool; returns its result and the PNG it produced, if any."""
        if name not in TOOL_NAMES:
            raise EmulatorError(f"unknown tool {name}")
        params = dict(arguments)
        if name == "quit":
            return self.quit(params), None
        if name == "wait_stable":
            return self.wait_stable(params), None
        timeout = max(int(params.get("timeout_s", default_timeout(name, params))), 1) + 30
        result = self.emulator.call(name, params, timeout)
        if name == "screenshot":
            png = result.pop("png_base64", None)
            return result, base64.b64decode(png) if png else None
        return result, None

    def wait_stable(self, params):
        """Consecutive frame_times windows until hold_s of them have their median in the band."""
        unknown = set(params) - {"min_ms", "max_ms", "hold_s", "window_s", "timeout_s"}
        if unknown:
            raise ValueError(f"unknown argument {sorted(unknown)[0]}: want min_ms, max_ms, hold_s, "
                             "window_s, timeout_s")
        low = float(params["min_ms"])
        high = float(params.get("max_ms", 1000))
        hold = float(params.get("hold_s", 5))
        window = float(params.get("window_s", 1))
        wait = int(params.get("timeout_s", 120))
        if not 0 < low < high:
            raise ValueError("want 0 < min_ms < max_ms")
        if not 0 < window <= 60 or not window <= hold <= 300:
            raise ValueError("want 0 < window_s <= 60 and window_s <= hold_s <= 300")
        if not hold < wait <= 900:
            raise ValueError("want hold_s < timeout_s <= 900")
        needed = math.ceil(hold / window - 1e-9)
        begin = time.monotonic()
        medians = []
        streak = 0
        while True:
            elapsed = time.monotonic() - begin
            if elapsed + window > wait:
                raise EmulatorError(
                    f"no stable scene within {wait} s: want {needed} windows of {window} s in a "
                    f"row with the median in [{low}, {high}] ms; last medians (ms, None = under 2 "
                    f"intervals): {medians[-10:]}")
            times = self.emulator.call("frame_times", {"seconds": window},
                                       default_timeout("frame_times", {"seconds": window}) + 30)
            error = guest_break_error(self.emulator.call("status", {"fps_window_ms": 0},
                                                         default_timeout("status", {}) + 30))
            if error is not None:
                raise error
            median = times.get("p50_ms") if times.get("frames", 0) >= 2 else None
            medians.append(None if median is None else round(median, 1))
            streak = streak + 1 if median is not None and low <= median <= high else 0
            if streak >= needed:
                return {"stable": True, "elapsed_s": round(time.monotonic() - begin, 2),
                        "windows": len(medians), "held_medians_ms": medians[-needed:],
                        "last": {key: times.get(key) for key in
                                 ("frames", "mean_ms", "fps", "p50_ms", "p99_ms", "max_ms")}}

    def quit(self, params):
        """Asks the emulator to stop, then confirms it by the debug server going away: the
        shutdown destroys the server, so the reply itself may be lost in the race."""
        wait = int(params.get("timeout_s", 30))
        if not 1 <= wait <= 120:
            raise ValueError("timeout_s must be 1 to 120")
        emulator = self.emulator
        if not emulator.listening():
            raise emulator.not_listening_error()
        begin = time.monotonic()
        try:
            reply = emulator.call("quit", {}, 10)
        except EmulatorError as error:
            # A lost reply is fine once the server is gone; an error it answered is not.
            if emulator.sock is not None or emulator.listening():
                raise
            reply = {"stopping": True, "reply": f"lost in the shutdown ({error})"}
        emulator.close()
        while emulator.listening():
            if time.monotonic() - begin >= wait:
                raise EmulatorError(
                    f"the emulator still answers on {emulator.address()} {wait} s after quit: the "
                    "frontend did not stop the emulation")
            time.sleep(0.25)
        return {**reply, "stopped": True, "elapsed_s": round(time.monotonic() - begin, 2),
                "next": "the main window stays open: close it (CloseMainWindow(); no dialog "
                        "once no game runs) so vibeden.ps1 run saves the log and the report"}

    def call_tool(self, name, arguments):
        result, png = self.run(name, arguments)
        content = [text(result)]
        if png is not None:
            content.insert(0, {"type": "image", "data": base64.b64encode(png).decode(),
                               "mimeType": "image/png"})
        return content

    def handle(self, message):
        """Returns the response to one JSON-RPC message, or None for a notification."""
        method = message.get("method")
        if "id" not in message:
            return None
        reply = {"jsonrpc": "2.0", "id": message["id"]}
        params = message.get("params") or {}
        if method == "initialize":
            wanted = params.get("protocolVersion")
            reply["result"] = {
                "protocolVersion": wanted if wanted in PROTOCOL_VERSIONS else PROTOCOL_VERSIONS[0],
                "capabilities": {"tools": {}},
                "serverInfo": {"name": "vibeden-debug", "version": "1"},
            }
        elif method == "ping":
            reply["result"] = {}
        elif method == "tools/list":
            reply["result"] = {"tools": TOOLS}
        elif method == "tools/call":
            try:
                content = self.call_tool(params.get("name"), params.get("arguments") or {})
                reply["result"] = {"content": content, "isError": False}
            except (EmulatorError, KeyError, ValueError, TypeError) as error:
                message_text = f"missing argument {error}" if isinstance(error, KeyError) else str(error)
                reply["result"] = {"content": [text(message_text)], "isError": True}
        else:
            reply["error"] = {"code": -32601, "message": f"method not found: {method}"}
        return reply


def serve(adapter, stdin, stdout):
    for line in stdin:
        if not line.strip():
            continue
        try:
            message = json.loads(line)
        except ValueError:
            response = {"jsonrpc": "2.0", "id": None,
                        "error": {"code": -32700, "message": "parse error"}}
        else:
            response = adapter.handle(message)
        if response is not None:
            stdout.write(json.dumps(response) + "\n")
            stdout.flush()


def call_once(adapter, request_text, out, stdout):
    """--call: one request, its JSON result on stdout, its PNG (if any) saved to `out`."""
    try:
        request = json.loads(request_text)
        result, png = adapter.run(request["method"], request.get("params") or {})
    except (EmulatorError, KeyError, ValueError, TypeError, AttributeError) as error:
        message = f"missing {error} in the request" if isinstance(error, KeyError) else str(error)
        stdout.write(json.dumps({"error": message}) + "\n")
        return 1
    if png is not None:
        if out:
            with open(out, "wb") as file:
                file.write(png)
            result["png"] = os.path.abspath(out).replace("\\", "/")
        else:
            result["png"] = "not saved: pass --out <path>"
    stdout.write(json.dumps(result, indent=1) + "\n")
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--server", default=os.environ.get("EDEN_NX2_DEBUG_SERVER", DEFAULT_SERVER),
                        help=f"host:port of EDEN_NX2_DEBUG_SERVER (default {DEFAULT_SERVER})")
    parser.add_argument("--call", metavar="JSON",
                        help='run one request and exit, e.g. \'{"method":"screenshot","params":{}}\'')
    parser.add_argument("--out", metavar="PNG", help="with --call: where to save the PNG")
    args = parser.parse_args()
    adapter = Adapter(Emulator(args.server))
    if args.call is not None:
        sys.exit(call_once(adapter, args.call, args.out, sys.stdout))
    serve(adapter, sys.stdin, sys.stdout)


if __name__ == "__main__":
    main()
