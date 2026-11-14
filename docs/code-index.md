# Índice do código: arquivos, estruturas e ferramentas

**Para que serve (usuário, 2026-11-12).** Antes de criar arquivo, ferramenta, harness, helper ou estrutura, procure aqui
(`AGENTS.md` 6, "Procure antes de construir"). **Quem cria, apaga ou renomeia um arquivo nosso** (cabeçalho SPDX
"Vibeden contributors") em `src/` ou `tools/` atualiza este índice **no mesmo commit** e roda
`python3 -I tools/code-index/code_index.py --check` (sem `PROBLEM`). `--skeleton` imprime as linhas que faltam, com a
descrição tirada do primeiro comentário do arquivo. Docs têm o seu índice em `docs/README.md`; os harnesses, as tabelas do
`AGENTS.md` 6.

## 1. Pontos de entrada e estruturas que já existem (curado; o código herdado não tem a marca e não é listado inteiro)

| Precisa de | Já existe | Onde |
| --- | --- | --- |
| Carregar um programa de shader dumpado, com SPH e cbufs, traduzir e emitir | caso oculto `[.native-shader-captured]`, pasta em `EDEN_NATIVE_SHADER_FIXTURES`; `EDEN_NATIVE_SPIRV_CHECK` liga a emissão; `EDEN_NATIVE_DESCRIPTOR_REPORT` escreve os descritores; `EDEN_NATIVE_INFO_REPORT` escreve por programa as contagens de `Shader::Info` (acessos globais não rastreados, valores indefinidos); `EDEN_NATIVE_LOWERED_REPORT` escreve um digest por programa nativo da pasta (`*_native_*.bin`) do que o lowering desta árvore faz dele (`WriteLoweredReport`, a coluna do lowering da impressão digital, `speed-round.md` V7.2); cobre compute, task, mesh, fragmento, vértice e geometria (S16.19); na nuvem, `NATIVE_IR_TEST=native_shader_captured.cpp ir_suite.sh` compila só ele | `src/tests/video_core/native_shader_captured.cpp` |
| Traduzir os mesmos programas dumpados pelo nosso tradutor e pelo de um fork e comparar o IR (valor contra forma) e os descritores | `run.sh <dump> <src do fork>`, `compare.py` | `tools/native-ir-diff/` |
| Baixar (lowering) um programa nativo e ver se aceita, para o zip inteiro; provar movimento puro no lowering | `drv.cpp` (aceita ou recusa por arquivo), `hash.cpp`, `cfg_cmp.cpp`, `modes.sh`; `proof.sh <dump> <arquivo> [<base>]` (resumo do `LoweredProgram` inteiro em 12 modos, S16.7; recusa produtor falho, saída parcial e base parcial, S16.48) com `proof_tests.sh` (os testes dele, com um `hash` de roteiro); `bitprobe.sh <dump> [amostras] [modo]` (bits de 12 a 104 que o lowering ignora, por opcode, por amostra) e `isa_bits.sh <dump> [modos]` (opcodes sem linha e bits que a tabela ISA não explica, e todo bit ligado no zip que o lowering ignora; S16.12), com `probe_corpus.h` (programas do zip sem repetição, modo, comparação do `LoweredProgram` inteiro) | `tools/native-lowering-diff/` |
| Ler os programas nativos de uma pasta de dump (`*_native_*.bin`, ou só os recusados) | `ForEachNativeProgram` (usado por `drv.cpp`, `hash.cpp`, `shadow_parity.cpp`, `scratch_check.cpp` e `probe_corpus.h`) | `tools/native-lowering-diff/corpus.h` |
| Saber, sem lista nenhuma do lowering como oráculo, se um registrador nativo dentro da reserva chega às palavras Maxwell sem proteção (troca o campo por dois registradores da reserva e decodifica a saída), no zip ou nos programas dos testes | `leak_check.sh <pasta> [modos] [<árvore>]` (S16.28, guarda 2 de S16.20.2); `leak_tests.sh [<arquivo de teste>] [<filtro>] [modos]` captura os programas que os casos baixam (`leak_capture.h`, forçado só no build da ferramenta) e roda o verificador sobre eles | `tools/native-lowering-diff/` |
| Saber, no zip inteiro, onde o lowering deixa passar sem sombra um registrador nativo dentro da própria reserva, contra a tabela de operandos da referência | `shadow_parity.sh <dump> <src da referência> [<árvore>]` (S16.22); `pressure_probe.h` lê a tabela de qualquer `PrepareRegisterPressure` chamando-a | `tools/native-lowering-diff/` |
| O host e o perfil de uma máquina real (limites, recursos, subgrupo, driver) para traduzir e emitir na nuvem como nela | `host_profile.py facts <perfil do vulkaninfo>` (fatos crus, um por linha); os arquivos das duas placas do usuário em `docs/reference/host-*/host-facts.txt`; o caso oculto os lê com `EDEN_NATIVE_HOST_FACTS` (S16.33) | `tools/host-profile/` |
| Ler e mexer no zip de dumps | `shader_zip.py` (`extract`, `add`, `drop`, `check`) | `tools/dumps/` |
| Ler o cache de pipelines do emulador (`vulkan.bin`): chaves, estágios juntos, ambiente de cada programa; extrair os programas como dumps | `pipeline_cache.py` (`list`, `summary`, `extract`; S16.33) | `tools/dumps/` |
| Rodar casos do tradutor e do IR sem o emulador | `ir_suite.sh '<filtro>'` (stub de log; `TranslateProgram` não liga por `Settings::values`; os objetos têm identidade de build, `build_identity.sh`, compartilhada com `native-mesh-harness/run.sh`, e `build_identity_tests.sh` a prova com duas árvores mínimas, R1-B2) | `tools/native-shader-harness/` |
| Emitir SPIR-V com o backend real e validar | harnesses com o Sirit: `native-hmma-harness`, `native-mesh-harness`, `native-interpolation-harness` | `tools/` |
| Conjunto de intervalos (inserir, apagar, intersectar) | `Common::RangeSet` (`boost::icl`; `Intersects` é `lower_bound`, sem filtro por página); `Common::PageFilteredRangeSet` (CQ4: o mesmo conjunto com um bit por página na frente, exato por página; `Intersects` negativo sem a árvore) | `src/common/range_sets.h`, `.inc`; `src/common/page_filtered_range_set.h` |
| Faixas descartadas pelo cache de texturas e a cópia publicada para outras threads | `DiscardedRanges::Set`, `DiscardWatch::Publish`/`ObserveGpuRead` | `src/video_core/texture_cache/depth_color_conversion.h` | Which shader converter a copy between a depth and a colour image of the same bytes takes (CopyImage, ConvertImage); X8_D24 <-> A8B8G8R8 ported from Frizti/Fritchii 4f5c531. |
| `src/video_core/texture_cache/discarded_ranges.h`, `discard_watch.h` |
| Trecho contíguo GPU→dispositivo, com cache | `MemoryManager::DeviceContiguousSize` (128 trechos em `contiguous_runs`, `video_core/contiguous_run_cache.h`: um trecho vale até uma mudança da tabela que o toque, desde `docs/speed-round.md` V8.3; `MemoryManager::ContiguousChange` em `Map`, `MapSparse`, `Unmap`) e `mapping_generation` (`video_core/map_generation.h`: sobe na entrada e na saída de `Map`, `MapSparse`, `Unmap`; protocolo do leitor no cabeçalho; os outros memos) | `src/video_core/memory_manager.h`, `.cpp` |
| Memória modificada pela GPU ou pela CPU, por página | `memory_tracker_base.h` e `word_manager.h`; `BufferCache::IsRegionGpuModified` (`gpu_modified_ranges`, um `PageFilteredRangeSet` desde o CQ4) | `src/video_core/buffer_cache/` |
| Estatísticas da thread de trás e do quadro | `BackStats` (`Enabled()`, `Stamp()`, `Add`, `LinePrints`), FrameStats (`frame_stats.h`), D2 a D5; níveis e grupos do relatório (`BackStatsSelection::Parse`, `Prints`) | `src/video_core/back_thread_stats.h`, `back_stats_selection.h`, `frame_stats.h`, `fence_wait_stats.h` |
| Escolha de comportamento com valor padrão, log e A/B | políticas L4 (`EDEN_POLICY`) | `src/core/policy_registry.h`; `docs/l4-policy-design.md` |
| Anel entre a frente e a trás da GPU | `GpuSplit` (`Reserve`, `Commit`, `Drain`, `WaitForBack`) | `src/video_core/gpu_split.h`, `.cpp` |
| Números de uma rodada do Windows | `perf_report.py` | `tools/perf-report/` |
| Índice e regras dos logs guardados | `logs_index.py --check` | `tools/logs-index/` |
| Perfil de CPU do Visual Studio em JSON | `diagsession_json.py` | `tools/diagsession-json/` |
| Build do MSVC aproximado na nuvem | `msvc-check/run.sh` | `tools/msvc-check/` |
| Portes de fork já levantados | a lista por item, com SHA | `docs/perf-ledger.md` 6 e 6.1; `docs/future-optimizations-plan.md` 9 |

## 2. Código nosso em `src/`, por pasta (gerado e conferido por `tools/code-index`)

A descrição vem do primeiro comentário do arquivo; quando ele não diz o que o arquivo é, a linha foi completada à mão.


### `src/common/`

| Arquivo | O que é |
| --- | --- |
| `src/common/page_filtered_range_set.h` | CQ4 (docs/perf-ledger.md 9.2): `Common::RangeSet` com um bit por página de 4 KiB na frente (bit ligado exatamente quando alguma faixa toca a página); `Intersects` negativo sem a árvore, `Subtract` sem consulta por página; puro |
| `src/common/log_budget.h` | Smell-D4: limitador de log que recomeça a cada partida (geração de sessão subida em `BackStats::BeginSession`; primeiras N e potências de dois); puro |
| `src/common/policy.h` | L4: tipos comuns das políticas (fronteira de aplicação, origem do valor, nível de log); base de `core/policy_registry.h` |

### `src/core/`

| Arquivo | O que é |
| --- | --- |
| `src/core/held_write_policy.h` | The grain of the dirty manager: the bytes one bit of a transformation's u32 mask stands for. A |
| `src/core/policy_registry.h` | Adapters reuse the leaf parsers; they do not introduce a second lexical rule. |
| `src/core/virtual_address_range.h` | Retain the existing empty-range behavior: an unaligned base still checks its page. |

### `src/core/hle/kernel/`

| Arquivo | O que é |
| --- | --- |
| `src/core/hle/kernel/address_arbiter_contract.h` | K1: helpers puros da arbitragem de endereço (metade baixa, alinhamento por tipo, comparação de 64 bits), testados no `address-arbiter-harness` |

### `src/core/hle/service/am/service/`

| Arquivo | O que é |
| --- | --- |
| `src/core/hle/service/am/service/native_video_codec_name.h` | Codecs a game can name in the Configure (101) buffer of the native video decoder. Only Av1 and Vp9 are |

### `src/core/hle/service/audio/`

| Arquivo | O que é |
| --- | --- |
| `src/core/hle/service/audio/nx2_audio_services.h` | Switch 2 audio services "auddmg:u" (virtual output devices) and "audsmx:u" (sound mixer streams), O1c of |
| `src/core/hle/service/audio/nx2_sysmix_ring.h` | Pure parts of the Switch 2 sound mixer ("audsmx:u") and virtual device ("auddmg:u") services: the arithmetic of the |

### `src/shader_recompiler/backend/spirv/`

| Arquivo | O que é |
| --- | --- |
| `src/shader_recompiler/backend/spirv/emit_spirv_mesh.cpp` | Switch 2 task and mesh programs (B4, docs/native-shader-gaps.md S15.44, closed in S15.48). Port of the native |

### `src/shader_recompiler/backend/`

| Arquivo | O que é |
| --- | --- |
| `src/shader_recompiler/backend/stage_support.h` | B4 (docs/native-shader-gaps.md S15.37): the Switch 2 task and mesh stages have a SPIR-V backend only. A backend |

### `src/shader_recompiler/frontend/ampere/lowering/`

| Arquivo | O que é |
| --- | --- |
| `src/shader_recompiler/frontend/ampere/lowering/attribute.h` | The attribute, geometry and system value family of the native lowering: ALD 0x321, AST 0x322, IPA 0x326/0x526, OUT 0x324/0x924, LEPC 0x34e, the geometry exit stub 0x357/0x957, ISBERD/ISBEWR 0x923/0x927, CSMTEST 0x80d, S2R/S2UR 0x919/0x9c3, CS2R 0x805, listed in `AttributeHandlers` |
| `src/shader_recompiler/frontend/ampere/lowering/bits.h` | The bit manipulation and move family of the native lowering: BREV 0x301 and UBREV 0x2be, FLO 0x300/0xd00 and UFLO 0x2bd, POPC 0x309/0xd09 and UPOPC 0x2bf, SGXT 0x81a, PRMT 0x816 and UPRMT 0x896, MOV 0x202/0x802/0xa02/0xc02 and UMOV 0x882/0xc82, listed in `BitHandlers` |
| `src/shader_recompiler/frontend/ampere/lowering/context.h` | The state of the native lowering: `Lowering::Program` (one pass of `LowerToMaxwellPass`: inputs, the scan before the loop, `LoweredProgram` result, relocations, flow state; `Fail`, `Finish`) and `Lowering::Context` (one native instruction: `insn`, remapped `opcode`, `predicate`, deferred refusals; `Reg(bit)`, the checked accessor every form reads a native register field through: refuses an undeclared field or a declared span that reaches the reserve, S16.28) with the helpers the forms share (`Emit`, `Base`, `UniformRegister`, `Operand`, `Materialize`, `MovImm`, `RightShiftU64Low`, ...); also `LoweredProgram`, `BarrierMode`, `HandlerEntry` (with the known bits and the declared forms of S16.13: `FormBits`, `CanonicalField`, `BitMask`, `Without`, `With`, `RowBitsWithout`) and `InternRefusal` (a refusal text that names a bit); S16.2, S16.8.1 |
| `src/shader_recompiler/frontend/ampere/lowering/control_branch.h` | The branch and exit family of the native lowering: BRA/BSSY B0/BSYNC B0 0x947/0x945/0x941, BRX/BRXU 0x949/0x958, EXIT 0x94d, discard 0x95b, the verified trap 0x95c, NOP 0x918, BAR.SYNC 0xb1d, WARPSYNC 0x348, listed in `ControlBranchHandlers` |
| `src/shader_recompiler/frontend/ampere/lowering/control_scope.h` | The scope, warp sync, call and return family of the native lowering: BREAK 0x942, full-mask WARPSYNC 0x948, CALL.REL.NOINC 0x944 and RET.REL.NODEC 0x950, listed in `ControlScopeHandlers` |
| `src/shader_recompiler/frontend/ampere/lowering/dispatch.h` | The dispatch table of the native lowering: `Lowering::Handlers[opcode]` (after the uniform remapping) is the family function of a form moved out of the switch of `LowerToMaxwellPass`, or null; built `constexpr` from each family's `{opcode, function}` list, an opcode listed twice fails the build; and, per raw opcode, the bits a native instruction may set (`KnownBitsOf`, `FirstUnexplainedBit`: the ISA row of `ampere_isa_table.h` with the entry's `extra_known`, or the entry's `own` mask for an opcode without a row), which `LowerToMaxwellPass` enforces before the form runs; and the declared forms of an opcode (`HandlerEntry::forms`, `CheckDeclaredForm`: per sub-form the decoded, don't-care and canonical bits, validated at compile time against the known bits); S16.2, S16.8.1, S16.12, S16.13 |
| `src/shader_recompiler/frontend/ampere/lowering/encodings.h` | The Maxwell encodings the native lowering (`lower_to_maxwell.h`) writes, by maxwell.inc name (`MaxwellOp::IAddRegister`; `Pt`: guard PT), Smell-D9 step 1, S16.2 |
| `src/shader_recompiler/frontend/ampere/lowering/float.h` | The single-precision float and conversion family of the native lowering: FADD, FMUL, FFMA, FMNMX, FSET, MUFU 0x308/0xb08/0xd08, FRND 0x307/0xb07, FSWZADD 0x822, F2F 0x304, F2I 0x305/0xb05/0xd05/0x311, I2F 0x306/0x312/0x906, I2FP 0x245/0xa45/0xc45/0x845, listed in `FloatHandlers` |
| `src/shader_recompiler/frontend/ampere/lowering/flow.h` | The flow helpers of the native lowering, moved from lambdas of `LowerToMaxwellPass`: `BranchesTo`, `BranchesThroughExclusivePathTo`, `WritesLink`, `EnteredFromOutside` (questions about the native code around a barrier, call or return form) and `ScanCancellationParentScopes(Program&)` (the scopes a BREAK cancels into); S16.10 |
| `src/shader_recompiler/frontend/ampere/lowering/half.h` | The half-precision family of the native lowering: HADD2 0x230/0x430/0x630, HMUL2 0x232/0x832/0xa32, HFMA2 0x231/0x431/0x631/0x831/0xa31, HSETP2 0x234/0x434, HSET2 0x233/0x433/0x633, HMNMX2 0x240/0x840, F2FP 0x23e/0xa3e, listed in `HalfHandlers` |
| `src/shader_recompiler/frontend/ampere/lowering/integer.h` | The vector integer add, address and logic family of the native lowering: IADD3 0x210/0x810/0xa10/0xc10, LEA 0xa11 and 0x211/0x811/0xc11, LOP3 0x212/0x812/0xa12/0xc12, IMNMX 0x217/0x817/0xa17/0xc17, IABS 0x213/0xa13/0xc13, SEL/FSEL 0x207/0x807/0xa07/0xc07/0x208/0x808/0xa08, listed in `IntegerHandlers`; also reached by the uniform 0x290/0x890, 0x291/0x891, 0x292/0x892 the driver remaps to them |
| `src/shader_recompiler/frontend/ampere/lowering/matrix.h` | The matrix family of the native lowering: MOVM 0x23a, LDSM 0x83b and HMMA.F16 0x23c, built from warp shuffles, listed in `MatrixHandlers` |
| `src/shader_recompiler/frontend/ampere/lowering/memory.h` | The memory family of the native lowering: LDC 0xb82, ULDC 0xab9/0xabb, shared 0x388/0x984/0x988, LDG 0x381/0x981, STG 0x386/0x986, local 0x387/0x983, LDGSTS 0xfae with 0x9af and 0x91a, RED 0x98e, ATOMS 0xf8c/0x38c, ATOMG 0x3a8/0x9a8, MEMBAR 0x992, ERRBAR 0x9ab, listed in `MemoryHandlers` |
| `src/shader_recompiler/frontend/ampere/lowering/multiply.h` | The integer multiply family of the native lowering: IMAD 0x224, 0x424/0x624, 0x824, 0xa24, 0xc24/0xe24, the wide and high multiplies 0x225/0x227/0x625/0x825, 0xa27, 0x827 and the uniform UIMAD.WIDE 0x2a5, IDP 0x226, listed in `MultiplyHandlers`; also reached by the uniform 0x2a4, 0x4a4, 0x8a4, 0x8a5 the driver remaps |
| `src/shader_recompiler/frontend/ampere/lowering/predicate.h` | The compare and predicate family of the native lowering: ISETP/FSETP 0x20b/0x80b/0xa0b/0xc0b/0x20c/0x80c/0xa0c/0xc0c, PLOP3 0x81c and the uniform UPLOP3 AND 0x89c, P2R 0x803, R2P 0x804 and UP2UR 0x883, listed in `PredicateHandlers` |
| `src/shader_recompiler/frontend/ampere/lowering/registers.h` | The Maxwell registers the native lowering reserves, by name: `ScratchA`..`ScratchE` (R250-R254), `ExtendedScratch0`..`9` (R240-R249), `UniformBankBase` (R216, UR0), `SavedVectorPredicates` (R238), `UniformPredicates` (R239), `SavedGuardPredicate` (= `ScratchD`); Smell-D9 step 2, S16.2 |
| `src/shader_recompiler/frontend/ampere/lowering/operands.h` | The register operands of each form of the native lowering, declared once (`RegisterOperand`: field bit, count or count function, read or write, vector or mapped uniform; `Registers`: the operands and `Shadow::Borrow`/`Refuse`), set on each `HandlerEntry::registers` and joined by raw opcode in `dispatch.h` (`RegistersOf`); `RequiresShadow` (the shadow decision of `LowerToMaxwellPass`: presumed fields 16, 24, 64 and the register form's 32, plus every declared vector operand) and the rewrite of `PrepareRegisterPressure` come from it; S16.20.2 guard 1, S16.28 |
| `src/shader_recompiler/frontend/ampere/lowering/scan.h` | `Lowering::ScanRegisterReserve(Program&)`: the scan of the native lowering before its loop that sets the register reserve (uniform bank use and lowest mapped register, async copy, matrix, signed wide multiply; `register_limit`, `reserved_register`); also what the test-only scratch collision checker uses to know a program's reserve |
| `src/shader_recompiler/frontend/ampere/lowering/shift.h` | The shift family of the native lowering (the pilot of S16.8.1): SHF 0x219/0xa19/0xc19, 0x419, 0x819 and the uniform USHF 0x299, 0x899, 0x499, one function per form (`Lowering::Outcome f(Context&)`), listed in `ShiftHandlers` |
| `src/shader_recompiler/frontend/ampere/lowering/texture_fetch.h` | The texture fetch, gather, query and surface family of the native lowering: TLD4 0xb63/0xf63, TLD 0xb66/0xf66, TXQ 0x370/0xb6f, TMML 0xb69, SULD 0xb97, SUST 0xb9b, listed in `TextureFetchHandlers` |
| `src/shader_recompiler/frontend/ampere/lowering/texture_sample.h` | The texture sample family of the native lowering: TEX 0xb60, the bindless cube sample 0x361, the uniform-handle sample 0xf60 and TXD 0xb6c, listed in `TextureSampleHandlers` |
| `src/shader_recompiler/frontend/ampere/lowering/uniform.h` | The uniform compare and select family of the native lowering: UISETP 0x28c/0x88c and USEL 0x287/0x887, the forms that swap the uniform predicate bank themselves, listed in `UniformHandlers`; the remapped 0x290/0x292/0x890/0x892 stay with the vector IADD3/LOP3 forms |
| `src/shader_recompiler/frontend/ampere/lowering/warp.h` | The warp family of the native lowering: VOTE 0x806, VOTEU 0x886, R2UR 0x3c2, SHFL 0xf89/0x989/0x589, MATCH 0x3a1, REDUX 0x3c4, listed in `WarpHandlers` |

### `src/shader_recompiler/`

| Arquivo | O que é |
| --- | --- |
| `src/shader_recompiler/ir_opt/global_memory/storage_info.h` | R7 (`docs/architecture-plan.md` 12.6.7): the types `GlobalMemoryToStorageBufferPass` and its three units share while it collects a program's storage buffers (`StorageBufferAddr`, `StorageInst`, `TrackResult`, `DynamicLeaf`, `PendingAccess`, `StorageInfo`), moved without change from the pass |
| `src/shader_recompiler/ir_opt/global_memory/address_tracking.h`, `src/shader_recompiler/ir_opt/global_memory/address_tracking.cpp` | R7, unit 1 of the storage buffer pass: the low address of a global access (`LowAddrInfo`, `TrackLowAddress`), the pointer search with the NVN bias and without it (`Bias`, `Track`, internal) and `CollectStorageBuffers`; also the instruction forms of `IsGlobalMemory` and `IsGlobalMemoryWrite` (the opcode forms are in `global_memory_opcodes.h`) |
| `src/shader_recompiler/ir_opt/global_memory/pointer_tables.h`, `src/shader_recompiler/ir_opt/global_memory/pointer_tables.cpp` | R7, unit 2: pointer arrays and tables, phases 1 and 2 of M17 (`TableEntryCandidate`, `CollectPointerSlots`, `DynamicTableEntries`, `BindPhaseTwoCandidates`; internal: `IsPointerSlot`, `ArrayForm`, `OffsetForm`, `DynamicArrayForm`, `ResolvePhiBases`) and the storage buffer budget of a stage (`StorageBufferLimit`); `docs/gpu-contract-inventory.md` 7.9.42, 7.9.46, 7.9.48 |
| `src/shader_recompiler/ir_opt/global_memory/store_extent_prover.h`, `src/shader_recompiler/ir_opt/global_memory/store_extent_prover.cpp` | R7, unit 3: the proven write extent of each storage buffer (`BufferWriteProof`, `ProveWriteExtents`; internal: `StoreProof`, `StoreExtentProver`); `docs/gpu-contract-inventory.md` 7.9.26; its direct case is "The store extent prover answers on its own, without the pass" (`[store-extent]` of `native_shader.cpp`) |
| `src/shader_recompiler/ir_opt/global_memory_opcodes.h` | R2 (`docs/architecture-plan.md` 12.6): the one table of the IR's global memory opcodes (`ROWS`: global opcode, storage pair, kind load/write/atomic, write width) and the functions the storage buffer pass reads from it (`Find`, `IsGlobalMemory`, `IsGlobalMemoryWrite`, `GlobalToStorage`, `GlobalWriteWidth`); a `static_assert` fails the build when an opcode of `opcodes.inc` named `...Global...` has no row or a row does not fit its name |
| `src/shader_recompiler/degradation.h` | R4 (`docs/architecture-plan.md` 12.6): the one list of what the shader translation gives up (`SHADER_DEGRADATIONS`: stable name, severity image/precision/informational, mirrored or not, description), the `Degradation` enum, `DEGRADATIONS`, and the per-program counters `Degradations` (`Shader::Info::degradations`); the backend records through `EmitContext::Degrade`, the passes through `program.info.degradations.Record`; `DegradationCount`, `WorstDegradation` and `DegradationList` (`shader_info.h`) read it, and `VideoCommon::NoteProgramDegradations` (`video_core/shader_cache.cpp`) says it once per program |
| `src/shader_recompiler/index_program.h` | A record index computed for each draw (docs/native-shader-gaps.md S13.25 and S13.28). The expression of the index of a |
| `src/shader_recompiler/translation_revision.h` | the two revisions both shader caches share and the history of their bumps: `RECORD_REVISION` (what a cached record means: the native lowering's output, the record format, a live environment's answer to a recorded read; each backend's `CACHE_VERSION` is its own `CACHE_VERSION_BASE` plus it, `vk_pipeline_cache.cpp`, `gl_shader_cache.cpp`) and `TRANSLATION_REVISION` (what is computed from a record; no longer drops the caches); `tools/native-shader-harness/fingerprint.sh check` fails when the archive's lowering or translation changed without the matching bump (`docs/architecture-plan.md` 12.6, R1; `docs/speed-round.md` V7.2) |

### `src/tests/common/`

| Arquivo | O que é |
| --- | --- |
| `src/tests/common/page_filtered_range_set.cpp` | testes do `PageFilteredRangeSet` contra o `RangeSet` puro (`[page-filtered-range-set]`; `cq-harness`) |
| `src/tests/common/log_budget.cpp` | testes do `LogBudget` (`[log-budget]`; compila sozinho com Catch2) |
| `src/tests/common/policy.cpp` | testes das políticas L4 (`policy-harness`) |
| `src/tests/common/policy_legacy_l4.h` | Frozen oracle from e4b5fd4. Never used by production or updated with its parsers. |
| `src/tests/common/policy_session_peer.cpp` | A second translation unit must observe the same object, not just equal defaults. |
| `src/tests/common/policy_session_peer.h` | acesso de teste ao estado da sessão de políticas (snapshot), para os testes de `policy.cpp` |

### `src/tests/core/`

| Arquivo | O que é |
| --- | --- |
| `src/tests/core/address_arbiter_contract.cpp` | testes do K1 (`[k1-kernel]`, opt-in) |
| `src/tests/core/address_arbiter_kernel.cpp` | Explicit opt-in: initializes guest kernel memory and real timers, without loading a game. |
| `src/tests/core/address_arbiter_wrappers.cpp` | ifdef K1_WRAPPER_EXTRACT |
| `src/tests/core/native_video_codec_name.cpp` | testes do nome do codec no `Configure` do decodificador nativo (`native-video-name-harness`) |
| `src/tests/core/nx2_sysmix_ring.cpp` | O1c (docs/ocarina-plan.md): the pure parts of the Switch 2 sound mixer and virtual device services. The service objects |

### `src/tests/video_core/`

| Arquivo | O que é |
| --- | --- |
| `src/tests/video_core/alias_cover.cpp` | D1 (docs/ocarina-walk-design.md 9.2) and the upload decision of P-2a (same doc, 39 and 41.2) against the real video_core/texture_cache/alias_cover.h. |
| `src/tests/video_core/clear_cover.cpp` | "The clear covers the image" and "the range lies inside": the two pure decisions of |
| `src/tests/video_core/contiguous_run_cache.cpp` | V8.3 (docs/speed-round.md): o memo do tamanho contíguo contra o `contiguous_run_cache.h` real, com uma tabela de páginas própria e um caso com threads contra um oráculo (`[contiguous-run]`, `frame-stats-harness`; mutações em `contiguous-run-mutants.sh`) |
| `src/tests/video_core/compute_write_order.cpp` | S16.44: as receitas e o bit pendente de `renderer_vulkan/compute_write_order.h` (`[policy-pure]`, `policy-harness`) |
| `src/tests/video_core/command_list_diag.cpp` | testes do diagnóstico `EDEN_LIST_DIAG=cmd` (`[cmd-diag]`, `command-list-harness`) |
| `src/tests/video_core/composite_owner.cpp` | Inventory 7.8 step 1: the production tracker (video_core/composite_owner.h) with real threads. |
| `src/tests/video_core/depth_color_conversion.cpp` | The converter of every depth/colour view pair and the A8B8G8R8 views of a colour image aliased with X8_D24, against the real video_core/texture_cache/depth_color_conversion.h (`ir_suite.sh` with `NATIVE_IR_TEST`). |
| `src/tests/video_core/descriptor_table.cpp` | V2.1 (docs/speed-round.md): o `Invalidate` preguiçoso do `texture_cache/descriptor_table.h` real contra uma cópia congelada da classe que limpava na hora, em sequências aleatórias de `Read`, escrita na memória, `Invalidate` e `Synchronize` (`[descriptor-table]`; `cq-harness`) |
| `src/tests/video_core/discarded_ranges.cpp` | The record of the images discarded without a download and the question an alarm asks of it |
| `src/tests/video_core/download_staging.cpp` | teste do staging de download: espera e invalida antes da leitura da CPU (`[download]`) |
| `src/tests/video_core/draw_path_stats.cpp` | V10.3 (docs/speed-round.md): os acumuladores e as linhas da medida do caminho do draw contra o `draw_path_stats.h` real, com um caso de duas threads publicando as corridas de macro (`[draw-path-stats]`, `frame-stats-harness`; mutações em `draw-path-mutants.sh`) |
| `src/tests/video_core/draw_end_outcomes.cpp` | D4 (docs/ocarina-walk-design.md 30 and 31) against the real video_core/draw_end_outcomes.h. |
| `src/tests/video_core/fence_manager_deferred.cpp` | 7.5.11 B2: FenceManager::SignalFenceCoalescedDeferred, the REAL video_core/fence_manager.h with stand-ins for the |
| `src/tests/video_core/fence_shutdown.cpp` | teste do desligamento do gerenciador de fences sem notificação perdida (`[fence-shutdown]`) |
| `src/tests/video_core/fence_wait_stats.cpp` | D5 (docs/ocarina-walk-design.md 30 and 31) against the real video_core/fence_wait_stats.h. |
| `src/tests/video_core/frame_stats.cpp` | Tests of video_core/frame_stats.h (docs/frame-stats-design.md 8.9). T1..T27 follow that |
| `src/tests/video_core/frame_stats_setting.cpp` | The FrameStats window option from the configuration file to the session's window (docs/ocarina-walk-design.md 21 and |
| `src/tests/video_core/gpu_written_list.cpp` | 15.13 passo 5(c) com 15.15 passo 3 (docs/gpu-produced-data-plan.md): a composição das palavras de uma entrada positiva contra o `gpu_written_list.h` real, com um oráculo que guarda o valor da GPU por byte sem olhar a proveniência (`[gpu-written-list]`, `gpu-written-lists-harness`) |
| `src/tests/video_core/gpu_written_registry.cpp` | 15.13 passos 2 a 4 e 6 com 15.15 e 15.17 (docs/gpu-produced-data-plan.md): o registro das escritas da GPU contra o `gpu_written_registry.h` real e o `Common::RangeSet` real (`[gpu-written-registry]`, `gpu-written-lists-harness`) |
| `src/tests/video_core/gpu_written_pages.cpp` | 15.13 passo 2 (docs/gpu-produced-data-plan.md): os bits das páginas escritas pela GPU e o memo de faixas contra o `gpu_written_pages.h` real; os dois primeiros casos são os do Lichii (`[gpu-written-pages]`, `gpu-written-lists-harness`) |
| `src/tests/video_core/gpu_timestamp.cpp` | docs/ocarina-walk-design.md 9.1 (P-1): the GPU timestamp of reports, against the real |
| `src/tests/video_core/health.cpp` | R5 (docs/architecture-plan.md 12.6.6): the [Health] block text (`FormatHealth`), the session reset, the program ledger (a hash once per session), the two forms of `StorageBufferSize` (fallback note only in the fallback branch), the native null reasons and the texture entry reasons (`[health]`; `NATIVE_IR_TEST=health.cpp ir_suite.sh`) |
| `src/tests/video_core/hmma_spirv_interpreter.h` | Test-only interpreter of the ACTUAL software HMMA function emitted by Sirit. No HMMA algorithm is implemented here: |
| `src/tests/video_core/mesh_draw.cpp` | B4 step 7 (docs/native-shader-gaps.md S15.44, S15-D15): video_core/mesh_draw.h, the pipeline and draw refusals of |
| `src/tests/video_core/mesh_state.cpp` | B4 step 6 (docs/native-shader-gaps.md S15.37 S15-B4, S15.44): video_core/mesh_state.h, the copy of the mesh state |
| `src/tests/video_core/mesh_stats.cpp` | B4 step 8 (docs/native-shader-gaps.md S15.44): video_core/mesh_stats.h, the [Mesh] line. tools/mesh-state-harness |
| `src/tests/video_core/native_hmma.cpp` | testes do HMMA compacto executando o SPIR-V emitido (`[native-hmma]`, `native-hmma-harness`) |
| `src/tests/video_core/native_mesh.cpp` | B4 step 5 (docs/native-shader-gaps.md S15.44, closed in S15.48): SPIR-V emission of task and mesh programs, read |
| `src/tests/video_core/native_acquire_fences.cpp` | V1 e V9 (docs/speed-round.md V1.2 e V9.1): a decisão de `engines/native_acquire_fences.h`, com o modo `quiet` contra o estado dos fences (`[policy-pure]`, `policy-harness`) |
| `src/tests/video_core/native_shader_captured.cpp` | o caso oculto dos dumps (`[.native-shader-captured]`: compute, task e mesh e, desde S16.19, fragmento, vértice e geometria com o host e o perfil da NVIDIA do usuário, `UserHost` e `UserProfile`, ou, com `EDEN_NATIVE_HOST_FACTS`, os de um arquivo de fatos pela réplica do construtor do `PipelineCache` (`HostFacts`, `ReplicaDevice`, `HostFromFacts`, `ProfileFromFacts`, `ComputeProfile`, `MeshLimitsFromFacts`; S16.33, conferida pelo caso oculto `[.host-facts]`); fase pelo endereço gravado, `.env` de S15-D33 quando existe; `LoadDumpedCode`, `ReadDumpEnv` e `DumpedGraphicsEnvironment` são o carregador comum) e o formato `[shader-dump-env]`; separado de `native_shader.cpp` (Smell-D12) |
| `src/tests/video_core/native_shader_environment.h` | `EmptyEnvironment`, o ambiente comum dos casos do tradutor nativo (`native_shader.cpp` e `native_shader_captured.cpp`) |
| `src/tests/video_core/pipeline_cache_owner.cpp` | V3.1 item 4 (docs/speed-round.md): a decisão e a linha de log de `renderer_vulkan/pipeline_cache_owner.h` (`[policy-pure]`, `policy-harness`) |
| `src/tests/video_core/query_publication.cpp` | 7.5.13: the publication sections of the query cache (video_core/query_cache/query_publication.h, the code |
| `src/tests/video_core/query_segments.cpp` | testes dos segmentos de oclusão (7.5, `query-segments-harness`) |
| `src/tests/video_core/query_segments_cases.h` | Scenarios of the occlusion packet (inventory 7.5.47) shared by the CPU test (query_segments.cpp) and the harness that |
| `src/tests/video_core/front_instance_loop.cpp` | C-2: o rastreador de laço de instância da frente contra uma réplica da máquina de modos de draw da trás, em fluxos aleatórios com e sem as escritas puladas (`[front-instance-loop]`; `cq-harness`) |
| `src/tests/video_core/shader_degradations.cpp` | R4: the degradation list (names, severities, mirrored fields, the line's text) and, per entry, a minimal program through the real passes or the real SPIR-V backend whose counter says how many times the path was taken, with a control at zero (`[degradations]`; `NATIVE_IR_TEST=shader_degradations.cpp NATIVE_IR_BACKEND_OBJ=<mesh out>/obj ir_suite.sh`) |
| `src/tests/video_core/shader_build_stats.cpp` | V4.3 (docs/speed-round.md): as linhas `[Shaders]` e `Shader builds:` e os contadores de construção de shaders, contra o `shader_build_stats.h` real (`[shader-build-stats]`, `frame-stats-harness`) |
| `src/tests/video_core/pipeline_cache_compaction.cpp` | V7.2 item 3 (docs/speed-round.md): o plano de compactação do arquivo do cache de pipelines contra o `pipeline_cache_compaction.h` real (`[pipeline-cache-compaction]`, `frame-stats-harness`; mutações em `compaction-mutants.sh`); a ida e volta pelo arquivo real é `[pipeline-cache-file]` em `native_shader.cpp` (`ir_suite.sh` com `NATIVE_IR_VIDEO_ENV=1`) |
| `src/tests/video_core/global_memory_opcodes.cpp` | R2: the global memory table against frozen copies of the four `switch` of the storage buffer pass and of its `Replace` (51133b6a), for every opcode; every `...Global...` opcode with its row and storage pair; `MayHaveSideEffects` against the write and atomic rows (`[global-memory-opcodes]`; `NATIVE_IR_TEST=global_memory_opcodes.cpp ir_suite.sh`) |
| `src/tests/video_core/front_method_class.cpp` | CQ5: a tabela de classe de método contra os dois `switch` que ela substituiu, congelados ali (`[front-method-class]`; `cq-harness`) |
| `src/tests/video_core/register_write_stats.cpp` | D3 (docs/ocarina-walk-design.md 9.3) against the real video_core/register_write_stats.h. |
| `src/tests/video_core/staging_invalidate.cpp` | Inventory 7.7.4/7.7.5: the immutable invalidation descriptor and InvalidateForRead are the production |
| `src/tests/video_core/upload_reorder.cpp` | T4.2: the upload reordering against the usage tracker (docs/t4-coherence-fix-plan.md, 10.5 and 10.5.13). |
| `src/tests/video_core/view_descriptor_index.cpp` | V2.1 (docs/speed-round.md): o `view_descriptor_index.h` real contra a varredura congelada que ele substitui, em sequências aleatórias de entrada no mapa, remoção de views com reuso de id, criação e remoção de canal (`[view-descriptor-index]`; `cq-harness`) |
| `src/tests/video_core/work_outcomes.cpp` | testes da classificação dos resultados de trabalho (`[work-outcomes]`) |


### `src/tests/video_core/native_lowering/`

| Arquivo | O que é |
| --- | --- |
| `src/tests/video_core/native_lowering/form_bits.cpp` | Cases of the unknown-bit check of the native lowering (`[native-lowering]`; S16.12, S16.13): one real word per S16.9 M4 form accepted and refused with one ignored bit flipped (the reason names bit and ISA row), bits 96-104, the same check in the barrier NoOp mode (M6), the TLD4 bit 79 declared beside its entry, the IADD3 0xa10 bits 92-95, the own masks of the opcodes without a row; the declared forms, family by family (a bit a form does not model, a canonical field with another value); builds with `g++ -I src ... -lCatch2Main -lCatch2` |
| `src/tests/video_core/native_lowering/register_operands.cpp` | Cases of the declared register operands of the native lowering (`[native-register-operands]`; S16.20.2 guard 1, S16.28): `Context::Reg` returns a declared register outside the reserve, refuses an undeclared field and a declared register left inside the reserve (the first refusal kept), reads the mapped uniform mirrors of a remapped opcode; builds with `g++ -I src ... -lCatch2Main -lCatch2` |
| `src/tests/video_core/native_lowering/scratch_collision.h` | Test only (S16.2, S16-D2): the scratch collision checker of the native lowering. `EffectOf` (registers a Maxwell word reads and writes, for the encodings the lowering writes; matched from maxwell.inc), `ReadsOperandAfterWrite` (the seed check behind `ClobbersOperand` of `native_shader.cpp`), `CheckLowered`/`LowerAndCheck` (per native instruction: a scratch below the reserve written over an operand read later, a scratch below the reserve written outside the destination, a saved guard predicate overwritten); `NativeRegisters`/`NativeOperands`: the native operands and destinations from the forms' declarations (`lowering/operands.h`, S16.28); `EffectOf` knows the 0xefc0 stage buffer pseudo instruction (a write reads its data) |
| `src/tests/video_core/native_lowering/scratch_collision.cpp` | Cases of the checker (`[native-lowering]`): finds each collision kind in a built sequence, finds nothing in real shift forms with operands just below the reserve; builds with `g++ -I src ... -lCatch2Main -lCatch2` |
### `src/video_core/buffer_cache/`

| Arquivo | O que é |
| --- | --- |
| `src/video_core/buffer_cache/binding_memo.h` | CQ2 (docs/gpu-contract-inventory.md 7.9.37): the memo of one binding position (key compared whole, value kept), the keys of the native storage, storage resolution and uniform memos, the effects record of a native storage binding and the mismatch totals of the verification (`EDEN_BACK_THREAD_STATS=...,verify`; `2` until `back-thread-split-plan.md` 3.29) |
| `src/video_core/buffer_cache/compute_storage_mask.h` | M17 fase 2, etapa B (docs/gpu-contract-inventory.md 7.9.50): `ComputeStorageMask`, as máscaras de 128 bits (dois `u64`) dos storage buffers de compute (ligar, testar, limpar, contar, percorrer em ordem crescente; as `u32` de gráficos não mudam) e `NoteWideComputeStorage`, a conta de um dispatch com mais de 32 storage buffers para a linha `Native storage bindings`; harness: `storage-cache-harness` |
| `src/video_core/buffer_cache/cache_buffer_size.h` | faixa de alocação de buffer do cache conferida contra estouro (`CheckedCacheBufferRange`), para a alocação e a união de sobreposições |
| `src/video_core/buffer_cache/gpu_written_registry.h` | 15.13 passos 2 a 4 e 6 com 15.15 e 15.17 (docs/gpu-produced-data-plan.md): `GpuWrittenRegistry`, do cache de buffers: bits com a faixa inteira do binding (memo), proveniência pegajosa `gpu_written_words` desde a primeira escrita, páginas de lista (efeitos de download aplicados inteiros, sempre), faixas além da janela de storage (o quarto limite) e o contador de reuso da CPU só em página de lista; puro |
| `src/video_core/buffer_cache/table_entry.h` | M17 fase 1 (docs/gpu-contract-inventory.md 7.9.42): a resolução pura de uma entrada de tabela de ponteiros na ligação de storage (`ResolveTableEntry`: holder, entrada mapeada, ponteiro; cada nulo com o seu motivo de `NativeStorageNull`) e `NO_TABLE_ENTRY` |
| `src/video_core/buffer_cache/upload_reorder_flow.h` | The upload reordering flow (docs/t4-coherence-fix-plan.md, 10.5.7 and 10.5.13), taken out of the Vulkan and BufferCache code so |

### `src/video_core/`

| Arquivo | O que é |
| --- | --- |
| `src/video_core/back_stats_selection.h` | Which lines of the statistics report print (docs/back-thread-split-plan.md 3.29 and 3.30): the parser of `EDEN_BACK_THREAD_STATS` (levels `1` or `basic`, `2` or `medium`, `3` or `full`; groups; `verify`; parts not recognised kept for the error line), `Mode` (the 0/1/2 of `BackStats::mode`) and `Prints` (level, group or alarm); on or off stays `Core::StatsEnvEnabled`; pure |
| `src/video_core/composite_owner.h` | Inventory 7.8, step 1: observe which thread runs Composite relative to the thread that runs TickWork. |
| `src/video_core/download_staging.h` | The wait may be empty only when the caller already owns a completed fence (async pop). |
| `src/video_core/draw_path_stats.h` | V10.3 (docs/speed-round.md), só estatística: coerência do draw com o último uso do mesmo pipeline, simulação de guardar 1, 2, 4 ou 8 draws por pipeline (DP0), cópias do uniform rápido e motivos de falta do memo de uniform, spans de textura por tabela compacta, lotes do `FlushCaching` por origem, corridas das escritas de macro da frente, anel por motor, custo por método e o registro de motores; as linhas de log de cada um; puro |
| `src/video_core/draw_end_outcomes.h` | D4 (docs/ocarina-walk-design.md 30 and 31), statistics only: where each draw.end of the 3D engine goes. The |
| `src/video_core/fence_shutdown.h` | The stop predicate and the transition to waiting use the same mutex. Otherwise a stop |
| `src/video_core/contiguous_run_cache.h` | V8.3 (docs/speed-round.md): o memo de `MemoryManager::DeviceContiguousSize`, um trecho invalidado só por mudança da tabela que o toque (alargada à página grande, intervalo fechado), com marca de mudança em curso e época; puro |
| `src/video_core/fence_wait_stats.h` | D5 (docs/ocarina-walk-design.md 30 and 31), statistics only: what the forced fence wait of an unmet native |
| `src/video_core/frame_stats.h` | Completion cadence of RendererVulkan::Composite on the CPU (docs/frame-stats-design.md). |
| `src/video_core/frame_stats_session.cpp` | Numbers `sessao N` in the log and in the file name. The only process-wide state of the feature, |
| `src/video_core/frame_stats_session.h` | Glue of the completion-cadence statistics (docs/frame-stats-design.md): the real clock, the |
| `src/video_core/gpu_written_list.h` | 15.13 passo 5(c) com 15.15 passo 3 (docs/gpu-produced-data-plan.md): `SplitByPage` (a entrada em pedaços por página, cada um traduzido) e `Compose` (base = cópia da submissão, bytes da proveniência lidos da memória baixada; sem cópia, a memória inteira); puro |
| `src/video_core/gpu_written_pages.h` | 15.13 passo 2 (docs/gpu-produced-data-plan.md): `GpuWrittenPages`, um bit pegajoso por página de 4 KiB do espaço de dispositivo que a GPU escreveu pelo cache de buffers na sessão (escritor: a trás; leitor: a frente, filtro das entradas de command list); `RangeMemo`, o memo de faixas já aplicadas a um conjunto idempotente; `SessionGpuWrittenPages`; puro |
| `src/video_core/gpu_timestamp.h` | The GPU timestamp of query reports (docs/ocarina-walk-design.md 9.1, P-1). Own port of |
| `src/video_core/health.h` | R5 (docs/architecture-plan.md 12.6.6): the health signs of a session (`VIDEO_HEALTH_SIGNS`: storage, textures, rejections; `NoteHealth`, only inside failing branches), the translation degradations summed per session (`NoteProgramHealth`, a ledger that counts a program hash once), `BeginHealthSession`, `TakeHealthSnapshot` and `FormatHealth`, the text of the `[Health]` block; pure |
| `src/video_core/health.cpp` | R5: `ReportHealth`, the `[Health]` block logged once per session (called by `System::ShutdownMainProcess`) |
| `src/video_core/host_shader_caps.h` | R3 (`docs/architecture-plan.md` 12.6): the Vulkan device to `Shader::Profile` and `Shader::HostTranslateInfo` mapping, pure: `DeviceCaps` (the device facts, one per `Device` getter), `HostPolicies` (the policies and the compute storage buffer limit, as parameters), `ProfileFromCaps`, `HostFromCaps`, `ComputeProfileFromCaps`, with the driver rules; the Vulkan `PipelineCache` fills `DeviceCaps` from the getters, the hidden case of the dumps from a facts file (`[.host-facts]` tests it) |
| `src/video_core/held_write_merge.h` | Compatibility signature; the leaf owns the strict parser and the registry reports errors. |
| `src/video_core/map_generation.h` | The mapping generation of one GPU address space (docs/gpu-contract-inventory.md 7.9.37, P1): a change scope that bumps on entry and on exit, and the reader protocol of every result kept from the page table |
| `src/video_core/mesh_draw.h` | Task and mesh pipelines and draws (B4 step 7, docs/native-shader-gaps.md S15.44 and S15.48; S15-D15 in S15.37): |
| `src/video_core/mesh_state.h` | The state a Switch 2 task or mesh program is translated with (B4, docs/native-shader-gaps.md S15.37 S15-B4, S15-D16 |
| `src/video_core/mesh_stats.h` | The [Mesh] line (B4 step 8, docs/native-shader-gaps.md S15.44 and S15.48): task and mesh pipelines and draws per |
| `src/video_core/register_write_stats.h` | D3 (docs/ocarina-walk-design.md 9.3), statistics only: the 3D engine's register writes that repeat |
| `src/video_core/shader_build_stats.h` | V4.3 (docs/speed-round.md), só estatística: carga do cache de pipelines, construções por etapa, esperas do Vulkan worker e as linhas `[Shaders] load:`, `[Shaders] slow:` e `Shader builds:`; puro |
| `src/video_core/pipeline_cache_compaction.h` | V7.2 item 3 (docs/speed-round.md): de que registros do arquivo do cache de pipelines (`vulkan.bin`) a carga o reescreve sem (falhou, velho pelo salt, chave repetida: fica o último que não falhou; pulado por recurso do dispositivo fica; carga parada, parcial ou com registro sem desfecho não reescreve, e diz por quê); puro. Consumidores: `PipelineCache::LoadDiskResources` (Vulkan) com `VideoCommon::LoadPipelines` (que devolve a faixa de cada registro, `PipelineFileRead`) e `VideoCommon::RewritePipelineFile` (`shader_environment.cpp`) |
| `src/video_core/shader_dump_env.h` | S15-D33: o ambiente de um programa dumpado (`<id>_<hash>_<estágio>.env`: endereço inicial, deslocamento, memórias, workgroup, leituras de cbuf), escrito pelo `DumpImpl` e lido pelo caso `[.native-shader-captured]`; puro |
| `src/video_core/staging_invalidate.h` | Immutable CPU-visibility descriptor of a download staging allocation (inventory 7.7.4/7.7.5). |
| `src/video_core/work_outcomes.h` | These are observations of existing exits, not instructions to execute or retry work. |

### `src/video_core/engines/`

| Arquivo | O que é |
| --- | --- |
| `src/video_core/engines/front_instance_loop.h` | C-2 (docs/ocarina-walk-design.md 38 e 41.1): o que a frente do split sabe do gerenciador de draws da trás (laço de instância, sink de métodos vazio) e a decisão de não mandar `draw.end` no laço e `vertex_buffer.first/count` com o mesmo valor; porte próprio do Fritchii `bd27dc7` |
| `src/video_core/engines/front_method_class.h` | CQ5 (docs/perf-ledger.md 9.2): a classe de cada método 3D (laço de instância; executável tratado fora do gerenciador de draws) numa tabela `constexpr` de um byte, lida por `FrontWrite` e `DrawManager::IsInstanceLoopMethod` |
| `src/video_core/engines/native_acquire_fences.h` | V1 e V9 (docs/speed-round.md V1.2 e V9.1): a decisão pura da política `native_acquire_fences` (modo `idle`, `force` ou `quiet`; ação no acquire nativo não satisfeito, forçar ou soltar sem forçar, em `quiet` pelo estado do gerenciador de fences, `FenceWaitStats::IsQuiet`, ausente conta como pendente; ação na conferência do canal suspenso em função de "volta ociosa" e "já forçou nesta suspensão", `Suspension`), lida por `Puller` |

### `src/video_core/host_shaders/`

| Arquivo | O que é |
| --- | --- |
| `src/video_core/host_shaders/convert_abgr8_to_x8d24.frag` | A8B8G8R8_UNORM -> X8_D24_UNORM (bytes 0 to 2 as the 24 depth bits), ported from Frizti/Fritchii 4f5c531 |
| `src/video_core/host_shaders/convert_x8d24_to_abgr8.frag` | X8_D24_UNORM -> A8B8G8R8_UNORM, the inverse, ported from Frizti/Fritchii 4f5c531 |
| `src/video_core/host_shaders/queries_segment_sum.comp` | version 450 |

### `src/video_core/list_diag/`

| Arquivo | O que é |
| --- | --- |
| `src/video_core/list_diag/blkcmp_flow.h` | The flow of the blkcmp capture (docs/list-diag-design.md, 3.8 and 12.3), taken out of BufferCache::BlkcmpCapture so that the harness |
| `src/video_core/list_diag/cmd.h` | Private command-list diagnostic. The reference is never an execution source. |
| `src/video_core/list_diag/config.h` | The configuration of the diagnostic (docs/list-diag-design.md, 12.2): a strict resolver, pure (no log, no globals). The environment |

### `src/video_core/query_cache/`

| Arquivo | O que é |
| --- | --- |
| `src/video_core/query_cache/query_publication.h` | Test hook point. The production build instantiates the sections with NoHook, an empty inline |
| `src/video_core/query_cache/sample_segments.h` | Steps of one packet. A packet is a sequence of steps: a slice (one occlusion query) or a zeroing (a Reset of the |

### `src/video_core/renderer_vulkan/`

| Arquivo | O que é |
| --- | --- |
| `src/video_core/renderer_vulkan/compute_write_order.h` | S16.44: as barreiras da ordem das escritas de compute (antes do dispatch, antes do render pass seguinte, no `WaitForIdle`) por modo da política `compute_write_order`, e o bit "escrita de compute pendente" do scheduler (`Tracker`); só inteiros, conferidos por `static_assert` em `vk_rasterizer.cpp` e `vk_scheduler.cpp`; porte próprio do Fritchii `57ed438cdc` |
| `src/video_core/renderer_vulkan/pipeline_cache_owner.h` | V3.1 item 4 (docs/speed-round.md): quem guarda o cache dos pipelines construídos no Vulkan, pela política `vk_pipeline_cache=auto/driver/app` (`auto` resolvido pelo `VkDriverId`: o driver nos proprietários da NVIDIA e da AMD), e a linha de log do valor efetivo; só inteiros e texto, ids conferidos por `static_assert` em `vk_pipeline_cache.cpp`; porte próprio do Fritchii `70b39fe1` |
| `src/video_core/renderer_vulkan/query_value_copy.h` | The dependency between two copies of query values (inventory 7.5.40 part 2, 7.5-B9): a transfer write that |

### `src/video_core/texture_cache/`

| Arquivo | O que é |
| --- | --- |
| `src/video_core/texture_cache/alias_cover.h` | D1 (docs/ocarina-walk-design.md 9.2): whether one alias copy of a joined image writes the whole new image; P-2a (same doc, 39 and 41.2) decides the join's upload with it (`DecideUpload`). |
| `src/video_core/texture_cache/bc_transcode.h` | Pure layout of the GPU ASTC -> BC1/BC3 transcode (inventory 7.11.12, item 4): where each level's |
| `src/video_core/texture_cache/buffer_texture_record.h` | What the draw does with the one record of a buffer-backed texture table that a one-element descriptor names |
| `src/video_core/texture_cache/buffer_texture_view.h` | The aspect an image view was created with, as the backend reports it (Vulkan: ImageView::ViewAspectMask). |
| `src/video_core/texture_cache/clear_cover.h` | "The clear covers the image" (docs/gpu-contract-inventory.md 7.10.8 and 7.10.11, step 1). |
| `src/video_core/texture_cache/discard_watch.h` | The alarms of the discard of contained images (docs/gpu-contract-inventory.md 7.10.18, step 2; a declared |
| `src/video_core/texture_cache/discarded_ranges.h` | The record of the images discarded without a download (docs/gpu-contract-inventory.md 7.10.16 and 7.10.18, step 2). |
| `src/video_core/texture_cache/resolve_stats.h` | What the view resolution of a graphics draw (TextureCache::FillImageViews, the `resolve` span) spends its time on: |
| `src/video_core/texture_cache/upload_staging.h` | Inventory 7.11-B4 (docs/gpu-contract-inventory.md 7.11.14, 7.11.15): the input staging buffer of |
| `src/video_core/texture_cache/view_descriptor_index.h` | V2.1 (docs/speed-round.md): o índice reverso view → (canal, descritor) dos mapas `image_views` de cada canal, que `TextureCache::RemoveImageViewReferences` usa no lugar da varredura (porte de Frizti/Fritchii 3871de9d); puro |
| `src/video_core/texture_cache/view_null_reason.h` | R5 (docs/architecture-plan.md 12.6.6, S16.16 M-6): `InvalidTextureEntryReason`, why a texture entry got the null view (address zero, past 40 bits, not mapped), classified only after `IsValidEntry` said no; pure |

## 3. Ferramentas nossas em `tools/`, por pasta

Uma linha por ferramenta; o que cada uma cobre e como rodar está no `README.md` dela, no `tools/README.md` e nas tabelas do `AGENTS.md` 6.

| Ferramenta | O que é | Arquivos |
| --- | --- | --- |
| `windows` | build, deploy, rodadas e logs no Windows do usuário (`vibeden.ps1`, perfis do `vibeden.local.psd1`; `tools/windows/README.md`) | `tools/windows/vibeden.local.example.psd1` |
| `nx2-audio-harness` | — | `tools/nx2-audio-harness/fakes/audio_core/audio_core.h`, `tools/nx2-audio-harness/fakes/audio_core/sink/sink.h`, `tools/nx2-audio-harness/fakes/audio_core/sink/sink_stream.h`, `tools/nx2-audio-harness/fakes/common/logging.h`, `tools/nx2-audio-harness/fakes/common/string_util.h`, `tools/nx2-audio-harness/fakes/core/core.h`, `tools/nx2-audio-harness/fakes/core/core_timing.h`, `tools/nx2-audio-harness/fakes/core/hle/kernel/k_event.h`, `tools/nx2-audio-harness/fakes/core/hle/service/audio/errors.h`, `tools/nx2-audio-harness/fakes/core/hle/service/ipc_helpers.h`, `tools/nx2-audio-harness/fakes/core/hle/service/kernel_helpers.h`, `tools/nx2-audio-harness/fakes/core/hle/service/service.h`, `tools/nx2-audio-harness/fakes/core/memory.h`, `tools/nx2-audio-harness/fakes/fmt/ranges.h` |
| `diagsession-json` | converts a Visual Studio CPU profile (`.diagsession`) into a compact JSON for diagnosis (`diagsession-json/README.md`); a diagnosis tool, not a harness. | `tools/diagsession-json/diagsession_json.py`, `tools/diagsession-json/test_diagsession_json.py` |
| `code-index` | confere que este índice lista todo arquivo nosso de `src/` e `tools/` e nada que sumiu (`--check`); `--skeleton` dá as linhas que faltam | `tools/code-index/code_index.py` |
| `back-stats-harness` | Stats-B1: o `Report` e o `BeginSession` reais de `video_core/back_thread_stats.cpp` (o `.cpp` é incluído no teste), com o log capturado: duas partidas no mesmo processo, resíduo de contadores de intervalo no fim da primeira, primeira janela da segunda; os níveis (`back-thread-split-plan.md` 3.29): analisador real, linhas por nível e grupo, os oito alarmes, cabeçalho, anúncio e linha de erro, e um relatório básico lido pelo `perf_report.py`; não cobre os chamadores, as outras threads que escrevem em `shared` nem a fiação em `core.cpp` e em `vk_pipeline_cache.cpp` | `tools/back-stats-harness/cases.cpp`, `tools/back-stats-harness/mutants.py`, `tools/back-stats-harness/run.sh` |
| `bc-encoder-harness` | shaders reais ASTC→RGBA8→BC1/BC3 na GPU, oráculo BC e layout `bc_transcode.h`; não cobre reserva, pool, cópia para a imagem BC nem scheduler de produção | `tools/bc-encoder-harness/gpu.cpp` |
| `cq-harness` | itens do caminho quente de `docs/perf-ledger.md` 9.2: CQ4, `common/page_filtered_range_set.h` real contra o `RangeSet` puro (oráculo diferencial, mapa exato por página, consultas à árvore no `Subtract`); CQ5, `video_core/engines/front_method_class.h` real contra os `switch` congelados (`fmt.sh` traz os cabeçalhos do fmt 12 que o `maxwell_3d.h` pede); C-2, `video_core/engines/front_instance_loop.h` real contra uma réplica da trás (modos de draw, sink, sombra) em fluxos aleatórios; V2.1 (`docs/speed-round.md`), `video_core/texture_cache/descriptor_table.h` real contra a classe congelada e `view_descriptor_index.h` real contra a varredura congelada; não cobre a fiação no cache de buffers, no `FrontWrite` nem nos leitores das tabelas no cache de texturas | `tools/cq-harness/fmt.sh`, `tools/cq-harness/mutants.py`, `tools/cq-harness/run.sh` |
| `clear-cover-harness` | cabeçalhos puros de 7.10: `texture_cache/clear_cover.h` (o clear cobre a imagem; faixa contida) e `texture_cache/discarded_ranges.h` (conjunto de intervalos dos descartes, função de cobertura, consulta da cópia publicada | `tools/clear-cover-harness/mutants.py`, `tools/clear-cover-harness/mutants.sh`, `tools/clear-cover-harness/run.sh` |
| `command-list-harness` | diagnóstico `EDEN_LIST_DIAG=cmd` (A3/A4) | `tools/command-list-harness/fakes/common/settings.h`, `tools/command-list-harness/fakes/core/core.h`, `tools/command-list-harness/fakes/video_core/control/channel_state.h`, `tools/command-list-harness/fakes/video_core/engines/kepler_compute.h`, `tools/command-list-harness/fakes/video_core/engines/maxwell_3d.h`, `tools/command-list-harness/fakes/video_core/gpu.h`, `tools/command-list-harness/fakes/video_core/guest_memory.h`, `tools/command-list-harness/fakes/video_core/memory_manager.h`, `tools/command-list-harness/fakes/video_core/rasterizer_interface.h`, `tools/command-list-harness/integration.cpp`, `tools/command-list-harness/mutants.py`, `tools/command-list-harness/run.sh`, `tools/command-list-harness/extract.py` |
| `common` | shared pieces of the harnesses (the mutation executor). | `tools/common/catch2_executor.py`, `tools/common/catch2_executor_controls.cpp`, `tools/common/header_mutants.py` |
| `dumps` | the single archive of dumped guest shaders, `docs/dumps/shaders.zip` (add an arrival, drop programs that are done with, extract all or one arrival, check against the manifest); its tests are `python3 -I tools/dumps/test_ | `tools/dumps/pipeline_cache.py`, `tools/dumps/shader_zip.py`, `tools/dumps/test_pipeline_cache.py`, `tools/dumps/test_shader_zip.py` |
| `frame-stats-harness` | Mutation check for inventory 7.8 step 1 (video_core/composite_owner.h) on the shared executor | `tools/frame-stats-harness/compaction-mutants.py`, `tools/frame-stats-harness/compaction-mutants.sh`, `tools/frame-stats-harness/composite-owner-mutants.py`, `tools/frame-stats-harness/composite-owner-mutants.sh`, `tools/frame-stats-harness/contiguous-run-mutants.py`, `tools/frame-stats-harness/contiguous-run-mutants.sh`, `tools/frame-stats-harness/draw-path-mutants.py`, `tools/frame-stats-harness/draw-path-mutants.sh`, `tools/frame-stats-harness/run.sh`, `tools/frame-stats-harness/setting-mutants.py`, `tools/frame-stats-harness/setting.sh`, `tools/frame-stats-harness/staging-invalidate-mutants.py`, `tools/frame-stats-harness/staging-invalidate-mutants.sh`, `tools/frame-stats-harness/work-mutants.py`, `tools/frame-stats-harness/work-mutants.sh` |
| `gpu-timestamp-harness` | P-1: `video_core/gpu_timestamp.h` real (fórmula do timestamp de report e regra de sessão); não cobre a fiação no `GPU::Impl` nem a política (essa é do `policy-harness`) | `tools/gpu-timestamp-harness/run.sh` |
| `gpu-written-lists-harness` | etapa 1 das command lists escritas pela GPU (`gpu-produced-data-plan.md` 15.13 e 15.15): `video_core/gpu_written_pages.h` real (bits por página, memo de faixas) `video_core/gpu_written_list.h` (composição contra um oráculo) e `video_core/buffer_cache/gpu_written_registry.h` (registro das escritas da GPU, com o `RangeSet` real); não cobre a fiação no cache de buffers, no split nem no `DmaPusher` | `tools/gpu-written-lists-harness/mutants.py`, `tools/gpu-written-lists-harness/run.sh` |
| `host-profile` | os fatos crus de um perfil do `vulkaninfo` (`facts`), num arquivo plano que o caso oculto dos dumps lê por `EDEN_NATIVE_HOST_FACTS`; `update` regrava e `check` confere os `docs/reference/host-*/host-facts.txt` (S16.33); testes em `python3 -I tools/host-profile/test_host_profile.py` | `tools/host-profile/host_profile.py`, `tools/host-profile/test_host_profile.py` |
| `logs-index` | generates `docs/logs/INDEX.md` (one row per kept run) and checks the rules of `docs/logs/README.md` (`python3 -I tools/logs-index/logs_index.py --check`; the script's docstring says what fails and what only warns). | `tools/logs-index/logs_index.py`, `tools/logs-index/test_logs_index.py` (its tests: `python3 -I tools/logs-index/test_logs_index.py`) |
| `docs-check` | keeps the project docs small and findable (`AGENTS.md` 10): size and line budgets, every project doc listed in `docs/README.md`, every doc and section label cited by `src/` and `tools/` still found (`--check`); `archive` moves sections to the doc's record; `--commits` checks the commit message limits | `tools/docs-check/docs_check.py`, `tools/docs-check/test_docs_check.py` |
| `memory-tracker-harness` | `memory_tracker_base.h` e `word_manager.h` reais | `tools/memory-tracker-harness/extract.py`, `tools/memory-tracker-harness/mutants.py`, `tools/memory-tracker-harness/mutants.sh`, `tools/memory-tracker-harness/run.sh`, `tools/memory-tracker-harness/stub/video_core/host1x/gpu_device_memory_manager.h` |
| `mesh-state-harness` | B4 passos 6 a 8: `video_core/mesh_state.h` real (hash, cópia, decisão de releitura do cabeçalho), `video_core/mesh_draw.h` (recusas de pipeline e de draw de task/mesh contra os limites do dispositivo) e `video_core/mesh_ | `tools/mesh-state-harness/mutants.py`, `tools/mesh-state-harness/run.sh` |
| `msvc-check` | approximation of the MSVC build with clang (`msvc-check/README.md`). | `tools/msvc-check/check.py`, `tools/msvc-check/run.sh`, `tools/msvc-check/selftest.py` |
| `native-ir-diff` | Investigation tool (native-shader-gaps.md S15.71 test 2, S15.73): the same dumped programs (`.ash` with `.env`) through our translator and a reference fork's, IR normalized and the differences grouped, known form marked | `tools/native-ir-diff/compare.py`, `tools/native-ir-diff/drv.cpp`, `tools/native-ir-diff/log_stub.cpp`, `tools/native-ir-diff/run.sh` |
| `native-lowering-diff` | Investigation tool (native-shader-gaps.md S15.16, S15.22): for every native program both barrier modes lower, compare the per-thread control flow the real | `tools/native-lowering-diff/bitprobe.cpp`, `tools/native-lowering-diff/bitprobe.sh`, `tools/native-lowering-diff/cfg_cmp.cpp`, `tools/native-lowering-diff/corpus.h`, `tools/native-lowering-diff/drv.cpp`, `tools/native-lowering-diff/hash.cpp`, `tools/native-lowering-diff/isa_bits.cpp`, `tools/native-lowering-diff/isa_bits.sh`, `tools/native-lowering-diff/modes.sh`, `tools/native-lowering-diff/pressure_probe.h`, `tools/native-lowering-diff/probe_corpus.h`, `tools/native-lowering-diff/proof.sh`, `tools/native-lowering-diff/proof_tests.sh`, `tools/native-lowering-diff/run.sh`, `tools/native-lowering-diff/scratch_check.cpp`, `tools/native-lowering-diff/shadow_parity.cpp`, `tools/native-lowering-diff/shadow_parity.py`, `tools/native-lowering-diff/shadow_parity.sh`, `tools/native-lowering-diff/shadow_parity_ref.cpp`, `tools/native-lowering-diff/tables.h`, `tools/native-lowering-diff/leak_check.cpp`, `tools/native-lowering-diff/leak_check.sh`, `tools/native-lowering-diff/leak_tests.sh`, `tools/native-lowering-diff/leak_capture.h` |
| `native-mesh-harness` | B4 passo 5: emissão SPIR-V de task e mesh com o backend real (`native_mesh.cpp`): epílogos, terminador, poda P1, P2/P3, `PerPrimitiveEXT` do fragmento; `spirv-val --target-env vulkan1.3`; P6 (`p6_words.cpp`, com `NATIVE_ | `tools/native-mesh-harness/mutants.py`, `tools/native-mesh-harness/p6_words.cpp`, `tools/native-mesh-harness/run.sh` |
| `native-s7-probe` | Builds tools/native-s7-probe/s7_probe.cpp against the frontend objects of tools/native-shader-harness/ir_suite.sh | `tools/native-s7-probe/run.sh`, `tools/native-s7-probe/s7_probe.cpp` |
| `native-shader-harness` | Mutation check of the buffer-backed texture handle forms (docs/native-shader-gaps.md S13.1 and S13.2) on the shared | `tools/native-shader-harness/buffer_texture_mutants.py`, `tools/native-shader-harness/buffer_texture_record_mutants.py`, `tools/native-shader-harness/buffer_texture_view_mutants.py`, `tools/native-shader-harness/build_identity.sh`, `tools/native-shader-harness/build_identity_tests.sh`, `tools/native-shader-harness/extract.py`, `tools/native-shader-harness/fingerprint.py`, `tools/native-shader-harness/fingerprint.sh`, `tools/native-shader-harness/index_program_mutants.py`, `tools/native-shader-harness/ir_mutants.py`, `tools/native-shader-harness/ir_mutants.sh`, `tools/native-shader-harness/ir_suite.sh`, `tools/native-shader-harness/log_stub.cpp`, `tools/native-shader-harness/mutants.py`, `tools/native-shader-harness/mutants.sh`, `tools/native-shader-harness/pass_unit.cpp`, `tools/native-shader-harness/run.sh`, `tools/native-shader-harness/storage_caps_mutants.py`, `tools/native-shader-harness/store_extent_mutants.py`, `tools/native-shader-harness/texture_pass_mutants.py`, `tools/native-shader-harness/test_fingerprint.py`, `tools/native-shader-harness/texture_pass_unit.cpp` |
| `native-texture-handle-probe` | The captured BRX tables of a dumped native program (<key>_brx_stage<N>.bin and .txt, shader_environment.cpp), placed | `tools/native-texture-handle-probe/brx_tables.h`, `tools/native-texture-handle-probe/make_translate_copy.py`, `tools/native-texture-handle-probe/probe.cpp`, `tools/native-texture-handle-probe/run.sh`, `tools/native-texture-handle-probe/stubs.cpp` |
| `perf-report` | the figures of a Windows round from its log and frame CSV (`perf-report/README.md`). | `tools/perf-report/perf_report.py`, `tools/perf-report/test_perf_report.py` |
| `policy-harness` | Mutate copies; compile each; run every target alone; count only normal assertion failures as kills. | `tools/policy-harness/mutants.py`, `tools/policy-harness/mutants.sh`, `tools/policy-harness/run.sh`, `tools/policy-harness/scenarios.py` |
| `qmd-harness` | casos do escalonador de QMD nativo (G3 do T1) | `tools/qmd-harness/mutants.py`, `tools/qmd-harness/mutants.sh`, `tools/qmd-harness/run.sh` |
| `query-segments-harness` | segmentos de oclusão, publicação de queries e o `fence_manager.h` real | `tools/query-segments-harness/gpu.cpp`, `tools/query-segments-harness/progress.cpp` |
| `register-write-harness` | D3: `video_core/register_write_stats.h` real (tabela dos métodos que repetem o valor do registrador, só estatística); não cobre a contagem em `Maxwell3D::ProcessDirtyRegisters` nem a origem da escrita | `tools/register-write-harness/mutants.py`, `tools/register-write-harness/run.sh` |
| `storage-cache-harness` | binding de storage por ponteiro nativo | `tools/storage-cache-harness/cases.cpp`, `tools/storage-cache-harness/mutants.py`, `tools/storage-cache-harness/run.sh`, `tools/storage-cache-harness/extract.py`, `tools/storage-cache-harness/fakes.h` |
| `upload-reorder-harness` | The mutations of docs/t4-coherence-fix-plan.md 10.5.9, made on COPIES of the real headers in a scratch directory (nothing of the | `tools/upload-reorder-harness/mutants.sh`, `tools/upload-reorder-harness/run.sh` |
| `upload-staging-harness` | 7.11-B4: a guarda `texture_cache/upload_staging.h` com a lógica real de reuso do `StagingBufferPool` do Vulkan (`Request`, `FreeDeferred`, `GetStagingBuffer`, `TryGetReservedBuffer`, `GetCache`, `ReleaseLevel`, extraídos sem alteração; a varredura com os buffers ociosos mantidos é de `speed-round.md` V3.1 item 3)  | `tools/upload-staging-harness/pool.cpp` |

