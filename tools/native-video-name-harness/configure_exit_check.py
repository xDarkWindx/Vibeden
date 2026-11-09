# SPDX-License-Identifier: GPL-3.0-or-later
"""V1-B1 structural check of INativeVideoCodec::Configure (native_video_decoder.cpp does not compile in the cloud):
the function has ONE error exit, the Warning built by FormatConfigureFailure, reached by every non-success result before
the response is built. Fails if that call is missing, is not guarded by `!result.IsSuccess()`, comes after the response, is
duplicated, or if the body returns early or logs a second refusal.
Usage: python3 -I configure_exit_check.py [path/to/native_video_decoder.cpp]"""
import re
import sys
from pathlib import Path
path = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[2] / "src/core/hle/service/am/service/native_video_decoder.cpp"
text = path.read_text()
start = text.index("    void Configure(HLERequestContext& ctx) {")
end = text.index("    void GetSubmissionEvent(", start)
body = text[start:end]
errors = []
calls = [m.start() for m in re.finditer(r"FormatConfigureFailure\(", body)]
if len(calls) != 1:
    errors.append(f"expected exactly one FormatConfigureFailure call, found {len(calls)}")
guard = body.find("if (!result.IsSuccess()) {")
response = body.find("IPC::ResponseBuilder rb")
if guard < 0 or not calls or not (guard < calls[0] < response):
    errors.append("the failure log is not guarded by `if (!result.IsSuccess())` before the response")
if re.search(r"\breturn\b", body):
    errors.append("Configure returns early: a path would skip the failure log")
if body.count("LOG_WARNING") != 1:
    errors.append(f"expected exactly one LOG_WARNING in Configure, found {body.count('LOG_WARNING')}")
if "ResultInvalidCombination" not in body or "ResultInvalidState" not in body:
    errors.append("the initial result assignments moved")
if errors:
    print("configure exit check FAILED:\n  " + "\n  ".join(errors))
    sys.exit(1)
print("configure exit check: one guarded Warning before the response, no early return")
