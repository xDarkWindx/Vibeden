# native-texture-handle-probe

Investigation tool (not a harness, asserts nothing) for `docs/native-shader-gaps.md` S13: it translates the `.ash` programs of a
`dump_guest_shaders` dump with the real translator and prints, per outcome of `TexturePass`, how many programs end there; then,
for every bindless texture use whose handle `BufferTexture::Tracker::FindForUse` cannot resolve, the **shape** of the handle
expression (opcodes only; cbuf banks and offsets, constants and shared nodes are shown), grouped by family. It also lists the
operations the buffer-backed path refuses (`MakeInst`) once the handle does resolve. Since S13.2 it also prints how many handle uses each form of the Tracker acted on (next-record, uniform-wrapper,
shift-product, address-select) and how many uniform wrappers were refused for lack of a proof. Since S13b (S13.11) the operations
are listed per (operation, type, depth) pair with the verdict of the pass's own table (`BufferTexture::Support`): accepted, needs the
null descriptor, refused. The capability is on unless `NULL_DESCRIPTOR=0`. Only programs the pass refused are inspected, so an
accepted pair shows up only next to a refused one in the same program.

`sh tools/native-texture-handle-probe/run.sh [dump dir]` (default: the S13 dump). `DEPTH=12` for deeper shapes, `FILTER=<hash>`
for one program. The translator runs on the code of the `.ash` behind a zeroed 0x50-byte header, with every cbuf word reading 0
(the dump has none): that is enough for the handle shapes, and not for the array-bounds check (`Buffer-backed texture array
bounds`), which reports a false refusal here. `Settings::values` and the logger are stubs (`stubs.cpp`), everything off.

Interference: `translate_copy.cpp` is generated from `translate_program.cpp` each run (cut before `TexturePass`); a change to the
pass order there is picked up on the next run.

Since S13c (S13.28) it also prints, for **every** program with a buffer-backed use (not only the refused ones), the decision TexturePass takes for each
use: one record read for each draw (`UniformExpression` of the index and `BuildIndexProgram`) or a table; how many programs have all, some or no use
as one record; the descriptors a program would have (since S13.33 by the identity `Descriptors::Add` uses: type, depth, root, field, stride, size query and index program; the size and count of a table are constant buffer words the dump lacks, so tables that differ only there count once, and the number is not a proof of a device limit); how many vertex programs have a buffer-backed use and a one-record use (what the refusal of a vertex join, S13c-B3, could reach; the dump does not say which vertex programs are joined); why a use is not one record
(the first opcode that is not a constant or a constant buffer word, or "a program of more than 64 nodes"); the node count of the programs; and the stride
of the uses that stay tables. The size of a table is a constant buffer word that the dump does not have, so the cap is not judged here.

Since S13d (S13.43) two knobs make the array-bounds check judge real numbers instead of refusing every table:
`CBUF_WORDS="<bank>:<offset>=<value>,..."` answers those constant buffer words instead of zero (for the Ocarina form A, the size
word of the root `cb0+1312`: `CBUF_WORDS=0:1320=98368`), and `DEVICE_LIMIT=<n>` sets the three descriptor limits the pass compares
a table with (unset: the translator's fallback policy, 1.024). The first line says which were set. The probe also prints the layout
of each use that stays a table (root, handle field, stride and exclusion fields, the latter found with `CBUF_WORDS` as the reader),
which is what the count of the table is made from. Refusal lines are cut at 200 characters (90 before).

Since S15.21 (commit 1) it also reads the programs with indirect branches, `<key>_brx_stage<N>.bin` with their `.txt`: the native
code is lowered with the real `LowerToMaxwell` and laid out as `shader_environment.cpp` does (zeroed header, address map after the
code), and each table's words are answered at the constant buffer bank and offset the Maxwell tracker
(`TrackIndirectBranchTable`) finds for that `BRX`, which is what the game's environment answers at run time (`brx_tables.h`).
Stage: header 0 is compute, else the digit (4 fragment, 3 geometry, else vertex). A line says how many such programs there are,
how many the lowering refuses, how many tables the tracker placed, and whether the `.txt` targets are `word / 16` (what the
Maxwell CFG branches to) or `(word - base) / 16` (the capture's convention; on the 2026-11-10 dump all 294 tables are the latter,
`docs/native-shader-gaps.md` S15.23).

`FLOAT_ARM=accept` judges as the policy `texture_handle_float_arm=accept` (S15.21, S15.25); unset, the refusal. On the
2026-11-10 dump, with `CBUF_WORDS=0:1320=98368 DEVICE_LIMIT=1048576`, the 11 programs refused by `Phi` pass with it and
no other program changes (S15.26).
