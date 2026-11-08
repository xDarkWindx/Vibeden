# K1 address arbitration checks

`sh tools/address-arbiter-harness/run.sh`: production pure helpers, plus the **unchanged** GetArg/SetArg/Convert
and WaitForAddress wrapper bodies extracted from svc.cpp. No kernel translation unit is built in Linux.
The wrapper test intercepts only the downstream SVC call and checks signed bit transport; it does not simulate an arbiter.
The same test compiles the real svc.cpp wrapper bodies in tests.exe; its other SVC entry point is renamed to avoid
exporting a second Call. No production test seam or replacement decoder is added.

Run mutations with `python3 -I tools/address-arbiter-harness/mutants.py`, then with `range` and `wrappers`.
All use tools/common/header_mutants.py and catch2_executor.py; only normal CHECK/REQUIRE failures count.
The wrapper mutations apply to an unchanged extraction of the production source; no regeneration is performed.

On Windows, build the `tests` target and run `tests.exe "[k1],[k1-wrapper],[k1-kernel]"`.
The opt-in kernel case owns an initialized System, runs on the kernel's existing host-process/thread APIs,
installs a test-owned page for the duration of the joined host threads, and exercises real reads, zero/positive/infinite
waits, signal and termination. It is not compiled or executed in cloud (AGENTS.md 6). Run the same source mutants
against a rebuilt tests.exe to confirm the full kernel integration there. The Linux extracted wrapper checks cannot
establish Windows compilation or actual scheduler behavior.

For sanitizers set `ASAN_OPTIONS=detect_leaks=0` in this executor; leak checking is not validated.
