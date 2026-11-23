// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// One translation unit for the thread rows: the REAL src/common/thread_budget.cpp and the Catch2 file the emulator's test
// target builds (src/tests/common/thread_budget.cpp). Included, not linked, so that thread_mutants.py can put a mutated
// copy of the .cpp or of a header first on the include path.
#include "common/thread_budget.cpp"
#include "tests/common/thread_budget.cpp"
