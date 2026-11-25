#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Ported from zortos293/lichii, branch nx2, aa891540 (tools/nx2/test_debug_mcp.py), without the
# cases of the tools left out of the port.

import base64
import io
import json
import os
import socket
import subprocess
import sys
import tempfile
import threading
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
# -I leaves the script's directory off sys.path.
sys.path.insert(0, HERE)

import debug_mcp  # noqa: E402

PNG_BYTES = b"\x89PNG fake"
PNG = base64.b64encode(PNG_BYTES).decode()


class FakeEmulator:
    """The debug server's wire protocol: one JSON request line, one JSON response line."""

    def __init__(self):
        self.listener = socket.socket()
        self.listener.bind(("127.0.0.1", 0))
        self.listener.listen()
        self.port = self.listener.getsockname()[1]
        self.requests = []
        # quit: "stop" answers and stops listening, "linger" answers and keeps listening,
        # "refuse" answers an error (no frontend exit path).
        self.on_quit = "stop"
        # frame_times medians to answer in turn, then the last one forever (None: one interval);
        # empty: the fixed answer below.
        self.medians = []
        threading.Thread(target=self.serve, daemon=True).start()

    def answer(self, request):
        method = request["method"]
        if method == "status":
            return {"result": {"title": "Test", "presents": 3}}
        if method == "frame_times" and self.medians:
            time.sleep(request["params"]["seconds"])
            median = self.medians.pop(0) if len(self.medians) > 1 else self.medians[0]
            if median is None:
                return {"result": {"frames": 1, "p50_ms": 33.0}}
            return {"result": {"frames": 30, "p50_ms": median, "mean_ms": median}}
        if method == "frame_times":
            return {"result": {"frames": 2, "intervals_ms": [16.7, 33.3], "truncated": False}}
        if method == "screenshot":
            return {"result": {"width": 1280, "height": 720, "png_base64": PNG}}
        if method == "read_memory":
            return {"result": {"address": request["params"]["address"], "hex": "0000803f"}}
        if method == "speed_limit":
            return {"result": {"previous": True, "on": request["params"].get("on", True)}}
        if method in ("input", "input_sequence"):
            return {"result": {"controller": "player1", "frames": 3}}
        if method == "quit":
            if self.on_quit == "refuse":
                return {"error": "no frontend registered an exit callback"}
            return {"result": {"stopping": True}}
        return {"error": f"unknown method \"{method}\""}

    def serve(self):
        while True:
            try:
                connection, _ = self.listener.accept()
            except OSError:
                return
            with connection, connection.makefile("rwb") as stream:
                for line in stream:
                    request = json.loads(line)
                    self.requests.append(request)
                    response = {"id": request["id"], **self.answer(request)}
                    stream.write(json.dumps(response).encode() + b"\n")
                    stream.flush()
                    if request["method"] == "quit" and self.on_quit == "stop":
                        self.listener.close()
                        return

    def close(self):
        self.listener.close()


class AdapterTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.fake = FakeEmulator()
        self.adapter = debug_mcp.Adapter(debug_mcp.Emulator(f"127.0.0.1:{self.fake.port}"))

    def tearDown(self):
        self.adapter.emulator.close()
        self.fake.close()
        self.temp.cleanup()

    def call(self, name, arguments=None):
        reply = self.adapter.handle({"jsonrpc": "2.0", "id": 1, "method": "tools/call",
                                     "params": {"name": name, "arguments": arguments or {}}})
        return reply["result"]

    def test_initialize_and_list(self):
        reply = self.adapter.handle({"jsonrpc": "2.0", "id": 0, "method": "initialize",
                                     "params": {"protocolVersion": "2025-03-26"}})
        self.assertEqual(reply["result"]["protocolVersion"], "2025-03-26")
        self.assertIn("tools", reply["result"]["capabilities"])
        newer = self.adapter.handle({"id": 0, "method": "initialize",
                                     "params": {"protocolVersion": "2099-01-01"}})
        self.assertEqual(newer["result"]["protocolVersion"], debug_mcp.PROTOCOL_VERSIONS[0])
        self.assertIsNone(self.adapter.handle({"method": "notifications/initialized"}))
        names = [tool["name"] for tool in self.adapter.handle({"id": 2, "method": "tools/list"})
                 ["result"]["tools"]]
        self.assertEqual(names, ["status", "frame_times", "screenshot", "log_tail", "log_filter",
                                 "read_memory", "search_memory", "input", "input_sequence",
                                 "speed_limit", "wait_stable", "quit"])
        self.assertEqual(self.adapter.handle({"id": 3, "method": "bogus"})["error"]["code"], -32601)

    def test_frame_times_is_forwarded(self):
        arguments = {"seconds": 0.5, "refresh_hz": 59.94}
        result = self.call("frame_times", arguments)
        self.assertFalse(result["isError"])
        self.assertEqual(json.loads(result["content"][0]["text"]),
                         {"frames": 2, "intervals_ms": [16.7, 33.3], "truncated": False})
        self.assertEqual(self.fake.requests[-1]["params"], arguments)
        # A null where a number belongs answers with a tool error; the adapter keeps serving.
        self.assertTrue(self.call("frame_times", {"seconds": None})["isError"])
        self.assertFalse(self.call("frame_times", {})["isError"])
        self.assertEqual(debug_mcp.default_timeout("frame_times", {}), 6)
        self.assertEqual(debug_mcp.default_timeout("frame_times", {"seconds": 59.5}), 61)

    def test_status_is_forwarded(self):
        result = self.call("status", {"fps_window_ms": 0})
        self.assertFalse(result["isError"])
        self.assertEqual(json.loads(result["content"][0]["text"])["title"], "Test")
        self.assertEqual(self.fake.requests[-1]["params"], {"fps_window_ms": 0})

    def test_memory_reads_are_forwarded(self):
        arguments = {"address": "0x8000001000", "size": 4, "as": "hex"}
        result = self.call("read_memory", arguments)
        self.assertFalse(result["isError"])
        self.assertEqual(json.loads(result["content"][0]["text"])["hex"], "0000803f")
        self.assertEqual(self.fake.requests[-1]["params"], arguments)
        # A tool the port left out is refused by the adapter before it reaches the emulator.
        left_out = self.call("read_gpu_memory", {"gpu_address": "0x5000", "size": 4})
        self.assertTrue(left_out["isError"])
        self.assertIn("unknown tool", left_out["content"][0]["text"])

    def test_input_waits_as_long_as_the_emulator(self):
        self.assertEqual(debug_mcp.default_timeout("input", {"frames": 600}), 40)
        sequence = {"steps": [{"frames": 300}, {"frames": 300, "buttons": ["A"]}]}
        self.assertEqual(debug_mcp.default_timeout("input_sequence", sequence), 40)
        self.assertEqual(debug_mcp.default_timeout("status", {}), 5)
        result = self.call("input_sequence", sequence)
        self.assertFalse(result["isError"])
        self.assertEqual(self.fake.requests[-1]["params"], sequence)

    def test_screenshot_becomes_image_content(self):
        result = self.call("screenshot")
        self.assertEqual(result["content"][0], {"type": "image", "data": PNG,
                                                "mimeType": "image/png"})
        self.assertNotIn("png_base64", result["content"][1]["text"])

    def test_emulator_errors_are_tool_errors(self):
        result = self.call("log_filter", {"filter": "*:Debug"})
        self.assertTrue(result["isError"])
        self.assertIn("unknown method", result["content"][0]["text"])

    def test_speed_limit_is_forwarded(self):
        result = self.call("speed_limit", {"on": False})
        self.assertFalse(result["isError"])
        self.assertEqual(json.loads(result["content"][0]["text"]), {"previous": True, "on": False})
        self.assertEqual(self.fake.requests[-1]["params"], {"on": False})

    def wait_stable(self, **arguments):
        result = self.call("wait_stable", {"window_s": 0.05, "hold_s": 0.15, **arguments})
        return result["isError"], result["content"][0]["text"]

    def test_wait_stable_skips_a_steady_loading_screen(self):
        # Loading at 60 fps, a window with one interval (its median would be in the band), two
        # windows in the band broken by a spike, then the scene at 30 fps.
        self.fake.medians = [16.7, None, 33.0, 33.1, 70.0, 33.2, 32.9, 33.4]
        failed, text = self.wait_stable(min_ms=25, max_ms=50, timeout_s=5)
        self.assertFalse(failed, text)
        result = json.loads(text)
        self.assertEqual(result["held_medians_ms"], [33.2, 32.9, 33.4])
        self.assertEqual(result["windows"], 8)
        self.assertEqual(self.fake.requests[-1]["params"], {"seconds": 0.05})

    def test_wait_stable_times_out_on_a_loading_screen(self):
        self.fake.medians = [16.7]
        failed, text = self.wait_stable(min_ms=25, max_ms=50, timeout_s=1)
        self.assertTrue(failed)
        self.assertIn("no stable scene within 1 s", text)
        self.assertIn("16.7", text)
        for bad in ({}, {"min_ms": 30, "max_ms": 20}, {"min_ms": 25, "hold_s": 0.01},
                    {"min_ms": 25, "timeout_s": 0}, {"min_ms": 25, "frames": 3}):
            self.assertTrue(self.call("wait_stable", bad)["isError"], bad)

    def test_quit_waits_for_the_server_to_go_away(self):
        result = self.call("quit")
        self.assertFalse(result["isError"], result)
        reply = json.loads(result["content"][0]["text"])
        self.assertTrue(reply["stopped"])
        self.assertIn("CloseMainWindow", reply["next"])
        self.assertEqual(self.fake.requests[-1], {"id": self.fake.requests[-1]["id"],
                                                  "method": "quit", "params": {}})
        # Nothing listens any more: a second quit says how to start the emulator.
        again = self.call("quit")
        self.assertTrue(again["isError"])
        self.assertIn("EDEN_NX2_DEBUG_SERVER", again["content"][0]["text"])

    def test_quit_fails_when_the_emulator_keeps_running(self):
        self.fake.on_quit = "linger"
        result = self.call("quit", {"timeout_s": 1})
        self.assertTrue(result["isError"])
        self.assertIn("still answers", result["content"][0]["text"])
        self.fake.on_quit = "refuse"
        refused = self.call("quit", {"timeout_s": 1})
        self.assertTrue(refused["isError"])
        self.assertIn("no frontend", refused["content"][0]["text"])
        self.assertTrue(self.call("quit", {"timeout_s": 0})["isError"])

    def test_restarted_emulator_is_reconnected(self):
        self.call("status")
        self.adapter.emulator.sock.close()
        self.adapter.emulator.sock = socket.create_connection(("127.0.0.1", self.fake.port))
        self.adapter.emulator.sock.close()
        self.adapter.emulator.sock = None
        self.assertFalse(self.call("status")["isError"])

    def test_missing_emulator_explains_how_to_start_it(self):
        self.fake.close()
        probe = socket.socket()
        probe.bind(("127.0.0.1", 0))
        port = probe.getsockname()[1]
        probe.close()
        adapter = debug_mcp.Adapter(debug_mcp.Emulator(f"127.0.0.1:{port}"))
        reply = adapter.handle({"id": 1, "method": "tools/call",
                                "params": {"name": "status", "arguments": {}}})
        self.assertTrue(reply["result"]["isError"])
        self.assertIn("EDEN_NX2_DEBUG_SERVER", reply["result"]["content"][0]["text"])

    def test_stdio_framing(self):
        stdin = io.StringIO('{"jsonrpc":"2.0","id":1,"method":"ping"}\n\nnot json\n')
        stdout = io.StringIO()
        debug_mcp.serve(self.adapter, stdin, stdout)
        lines = [json.loads(line) for line in stdout.getvalue().splitlines()]
        self.assertEqual(lines[0], {"jsonrpc": "2.0", "id": 1, "result": {}})
        self.assertEqual(lines[1]["error"]["code"], -32700)

    def test_runs_as_a_process(self):
        done = subprocess.run([sys.executable, "-I", os.path.join(HERE, "debug_mcp.py"),
                               "--server", f"127.0.0.1:{self.fake.port}"],
                              input='{"jsonrpc":"2.0","id":5,"method":"tools/call","params":'
                                    '{"name":"status","arguments":{}}}\n',
                              capture_output=True, text=True, timeout=30)
        self.assertEqual(done.returncode, 0, done.stderr)
        reply = json.loads(done.stdout)
        self.assertEqual(reply["id"], 5)
        self.assertFalse(reply["result"]["isError"])


    def test_call_once_saves_the_screenshot(self):
        out = os.path.join(self.temp.name, "shot.png")
        stdout = io.StringIO()
        code = debug_mcp.call_once(self.adapter, '{"method":"screenshot","params":{"height":360}}',
                                   out, stdout)
        self.assertEqual(code, 0)
        result = json.loads(stdout.getvalue())
        self.assertEqual(result["width"], 1280)
        self.assertNotIn("png_base64", result)
        self.assertEqual(result["png"], os.path.abspath(out).replace("\\", "/"))
        with open(out, "rb") as file:
            self.assertEqual(file.read(), PNG_BYTES)
        self.assertEqual(self.fake.requests[-1]["params"], {"height": 360})

    def test_call_once_without_out_says_where_the_png_went(self):
        stdout = io.StringIO()
        self.assertEqual(debug_mcp.call_once(self.adapter, '{"method":"screenshot"}', None, stdout), 0)
        self.assertIn("--out", json.loads(stdout.getvalue())["png"])

    def test_call_once_reports_errors_as_json(self):
        for request in ('{"method":"log_filter","params":{"filter":"*:Debug"}}', '{"params":{}}',
                        'not json', '{"method":"bogus"}', '[1]'):
            stdout = io.StringIO()
            self.assertEqual(debug_mcp.call_once(self.adapter, request, None, stdout), 1, request)
            self.assertIn("error", json.loads(stdout.getvalue()), request)

    def test_call_runs_from_the_command_line(self):
        out = os.path.join(self.temp.name, "cli.png")
        script = os.path.join(HERE, "debug_mcp.py")
        server = f"127.0.0.1:{self.fake.port}"
        done = subprocess.run([sys.executable, "-I", script, "--server", server, "--call",
                               '{"method":"screenshot"}', "--out", out],
                              capture_output=True, text=True, timeout=30)
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(json.loads(done.stdout)["height"], 720)
        self.assertTrue(os.path.isfile(out))
        failed = subprocess.run([sys.executable, "-I", script, "--server", server, "--call",
                                 '{"method":"log_filter","params":{"filter":"x"}}'],
                                capture_output=True, text=True, timeout=30)
        self.assertEqual(failed.returncode, 1)
        self.assertIn("unknown method", json.loads(failed.stdout)["error"])


if __name__ == "__main__":
    unittest.main()
