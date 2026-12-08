#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Plays a route (docs/debug-server.md 4.4): the steps that take a reference game to its measuring
point, kept as data in tools/debug-server/routes/, through the debug server's tools.

  python -I tools/debug-server/run_route.py tools/debug-server/routes/ocarina-under-balcony.json
  python -I tools/debug-server/run_route.py <route> --from 5      # resume at step 5
  python -I tools/debug-server/run_route.py <route> --check       # parse only

A route is a JSON object: program_id (16 hex digits; the running game must have it), title, scene,
optional note, and steps. A step is {"call": <tool>, "params": {...}}, {"sleep_s": <seconds>} or
{"until_uptime_s": <seconds>} (sleeps until the debug server has run that long, about the time
since the game loaded; nothing when already past), with an optional "note" and "expect" (what its
screenshot should show). One JSON line per step on
stdout; screenshots go to --out-dir. Stops at the first failing step, exit status 1, and after any
step once the game has broken execution (status guest_breaks: a panicked game can keep presenting).
Standard library only.
"""

import argparse
import json
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import debug_mcp  # noqa: E402

SCHEMAS = {tool["name"]: tool["inputSchema"] for tool in debug_mcp.TOOLS}
ROUTE_KEYS = {"program_id", "title", "scene", "note", "steps"}
STEP_KEYS = {"call", "params", "sleep_s", "until_uptime_s", "note", "expect"}
WAITS = ("sleep_s", "until_uptime_s")


class RouteError(Exception):
    pass


def check_step(index, step):
    if not isinstance(step, dict):
        raise RouteError(f"step {index}: a step is an object")
    unknown = set(step) - STEP_KEYS
    if unknown:
        raise RouteError(f"step {index}: unknown key {sorted(unknown)[0]}: want {sorted(STEP_KEYS)}")
    for key in ("note", "expect"):
        if key in step and not isinstance(step[key], str):
            raise RouteError(f"step {index}: {key} is a string")
    kinds = [key for key in ("call", *WAITS) if key in step]
    if len(kinds) != 1:
        raise RouteError(f"step {index}: want exactly one of call, sleep_s, until_uptime_s")
    if kinds[0] in WAITS:
        seconds = step[kinds[0]]
        if isinstance(seconds, bool) or not isinstance(seconds, (int, float)) or not 0 < seconds <= 600:
            raise RouteError(f"step {index}: {kinds[0]} must be a number in (0, 600]")
        if "params" in step:
            raise RouteError(f"step {index}: {kinds[0]} takes no params")
        return
    name = step["call"]
    if name not in SCHEMAS:
        raise RouteError(f"step {index}: unknown tool {name!r}: want one of {sorted(SCHEMAS)}")
    params = step.get("params", {})
    if not isinstance(params, dict):
        raise RouteError(f"step {index}: params is an object")
    schema = SCHEMAS[name]
    unknown = set(params) - set(schema.get("properties", {}))
    if unknown:
        raise RouteError(f"step {index}: {name} has no argument {sorted(unknown)[0]}")
    missing = set(schema.get("required", [])) - set(params)
    if missing:
        raise RouteError(f"step {index}: {name} needs {sorted(missing)[0]}")


def load_route(path):
    """The route in the file, checked: keys, tools and their argument names (the emulator checks
    the values when the step runs)."""
    try:
        with open(path, encoding="utf-8") as file:
            route = json.load(file)
    except (OSError, ValueError) as error:
        raise RouteError(f"{path}: {error}") from error
    if not isinstance(route, dict):
        raise RouteError(f"{path}: a route is an object")
    unknown = set(route) - ROUTE_KEYS
    if unknown:
        raise RouteError(f"{path}: unknown key {sorted(unknown)[0]}: want {sorted(ROUTE_KEYS)}")
    program_id = route.get("program_id")
    if not isinstance(program_id, str) or len(program_id) != 16 or \
            any(c not in "0123456789ABCDEF" for c in program_id):
        raise RouteError(f"{path}: program_id must be 16 upper-case hex digits")
    for key in ("title", "scene"):
        if not isinstance(route.get(key), str) or not route[key]:
            raise RouteError(f"{path}: {key} is a non-empty string")
    steps = route.get("steps")
    if not isinstance(steps, list) or not steps:
        raise RouteError(f"{path}: steps is a non-empty list")
    for index, step in enumerate(steps):
        check_step(index, step)
    return route


def wait_for_server(emulator, seconds, sleep=time.sleep):
    """The server listens once the game has loaded: wait for it, so a route can start with the boot."""
    deadline = time.monotonic() + seconds
    while not emulator.listening():
        if time.monotonic() >= deadline:
            raise emulator.not_listening_error()
        sleep(0.5)


def play(adapter, route, out_dir, start, stdout, sleep=time.sleep):
    """Runs the steps from index start on; returns the exit status."""
    def emit(record):
        stdout.write(json.dumps(record) + "\n")
        stdout.flush()

    steps = route["steps"]
    if not 0 <= start < len(steps):
        emit({"error": f"--from {start}: the route has steps 0 to {len(steps) - 1}"})
        return 1
    try:
        status, _ = adapter.run("status", {"fps_window_ms": 0})
    except debug_mcp.EmulatorError as error:
        emit({"step": "status", "error": str(error)})
        return 1
    uptime = (status.get("uptime_s", 0.0), time.monotonic())
    if status.get("program_id") != route["program_id"]:
        emit({"step": "status", "error": f"the running game is {status.get('program_id')} "
              f"({status.get('title')}), the route is for {route['program_id']} ({route['title']})"})
        return 1

    def broke(record, index):
        """After a step: an error record when the game broke execution (frames go on regardless)."""
        try:
            now, _ = adapter.run("status", {"fps_window_ms": 0})
        except debug_mcp.EmulatorError as error:
            return {**record, "error": f"status after the step: {error}", "resume": f"--from {index}"}
        error = debug_mcp.guest_break_error(now)
        return None if error is None else {**record, "error": str(error)}

    if (error := broke({"step": "status"}, start)) is not None:
        emit(error)
        return 1
    for index in range(start, len(steps)):
        step = steps[index]
        record = {"step": index, **{key: step[key] for key in ("note", "expect") if key in step}}
        if "sleep_s" in step or "until_uptime_s" in step:
            seconds = step.get("sleep_s")
            if seconds is None:
                seconds = max(0.0, step["until_uptime_s"] - uptime[0] - (time.monotonic() - uptime[1]))
            sleep(seconds)
            emit({**record, "slept_s": round(seconds, 2)})
            if (error := broke(record, index + 1)) is not None:
                emit(error)
                return 1
            continue
        try:
            result, png = adapter.run(step["call"], step.get("params", {}))
        except (debug_mcp.EmulatorError, KeyError, ValueError, TypeError) as error:
            emit({**record, "call": step["call"], "error": str(error),
                  "resume": f"--from {index}"})
            return 1
        if png is not None:
            os.makedirs(out_dir, exist_ok=True)
            path = os.path.join(out_dir, f"step-{index:02d}.png")
            with open(path, "wb") as file:
                file.write(png)
            result["png"] = os.path.abspath(path).replace("\\", "/")
        emit({**record, "call": step["call"], "result": result})
        if step["call"] != "quit" and (error := broke(record, index + 1)) is not None:
            emit(error)
            return 1
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("route", help="the route's JSON file")
    parser.add_argument("--server", default=os.environ.get("EDEN_NX2_DEBUG_SERVER",
                                                           debug_mcp.DEFAULT_SERVER))
    parser.add_argument("--from", dest="start", type=int, default=0, help="first step to run")
    parser.add_argument("--out-dir", default="route-shots", help="where screenshots go")
    parser.add_argument("--wait-server", type=float, default=180,
                        help="seconds to wait for the debug server to listen (default 180)")
    parser.add_argument("--check", action="store_true", help="only parse the route")
    args = parser.parse_args()
    try:
        route = load_route(args.route)
    except RouteError as error:
        print(json.dumps({"error": str(error)}))
        sys.exit(1)
    if args.check:
        print(json.dumps({"route": args.route, "steps": len(route["steps"])}))
        return
    adapter = debug_mcp.Adapter(debug_mcp.Emulator(args.server))
    try:
        wait_for_server(adapter.emulator, args.wait_server)
    except debug_mcp.EmulatorError as error:
        print(json.dumps({"error": str(error)}))
        sys.exit(1)
    sys.exit(play(adapter, route, args.out_dir, args.start, sys.stdout))


if __name__ == "__main__":
    main()
