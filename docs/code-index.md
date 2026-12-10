# Índice do código: arquivos, estruturas e ferramentas

**Para que serve (usuário, 2026-11-12).** Antes de criar arquivo, ferramenta, harness, helper ou estrutura, procure aqui
(`AGENTS.md` 2, "Procure antes de construir"). **Quem cria, apaga ou renomeia um arquivo nosso** (cabeçalho SPDX
"Vibeden contributors") em `src/` ou `tools/` atualiza este índice **no mesmo commit** e roda
`python3 -I tools/code-index/code_index.py --check` (sem `PROBLEM`); `--skeleton` imprime as linhas que faltam. Docs têm
o seu índice em `docs/README.md`.

## 1. Pontos de entrada e estruturas que já existem (curado; o código herdado não tem a marca e não é listado inteiro)

| Precisa de | Já existe | Onde |
| --- | --- | --- |
| Carregar um programa de shader dumpado, com SPH e cbufs, traduzir e emitir | caso oculto `[.native-shader-captured]`, pasta em `EDEN_NATIVE_SHADER_FIXTURES`; `EDEN_NATIVE_SPIRV_CHECK` liga a emissão, e `EDEN_NATIVE_DESCRIPTOR_REPORT`, `EDEN_NATIVE_INFO_REPORT` e `EDEN_NATIVE_LOWERED_REPORT` escrevem relatórios (`docs/env-switches.md`) | `src/tests/video_core/native_shader_captured.cpp` |
| Traduzir os mesmos programas dumpados pelo nosso tradutor e pelo de um fork e comparar o IR (valor contra forma) e os descritores | `run.sh <dump> <src do fork>`, `compare.py` | `tools/native-ir-diff/` |
| Baixar (lowering) um programa nativo e ver se aceita, para o zip inteiro; provar movimento puro no lowering | `drv.cpp`, `hash.cpp`, `modes.sh`; `proof.sh` resume os programas em 12 modos (S16.2, S16.48), com `proof_tests.sh`; `bitprobe.sh` e `isa_bits.sh` inspecionam a tabela ISA (S16.28) | `tools/native-lowering-diff/` |
| Ler os programas nativos de uma pasta de dump (`*_native_*.bin`, ou só os recusados) | `ForEachNativeProgram` (usado por `drv.cpp`, `hash.cpp`, `shadow_parity.cpp`, `scratch_check.cpp` e `probe_corpus.h`) | `tools/native-lowering-diff/corpus.h` |
| Saber, sem lista nenhuma do lowering como oráculo, se um registrador nativo dentro da reserva chega às palavras Maxwell sem proteção (troca o campo por dois registradores da reserva), no zip ou nos programas dos testes | `leak_check.sh` testa vazamento de registradores reservados com dumps ou programas capturados por `leak_tests.sh` (S16.28, guarda 2 de S16.20.2) | `tools/native-lowering-diff/` |
| Saber, no zip inteiro, onde o lowering deixa passar sem sombra um registrador nativo dentro da própria reserva, contra a tabela de operandos da referência | `shadow_parity.sh` compara tabelas de operandos com `pressure_probe.h` (S16.22) | `tools/native-lowering-diff/` |
| O host e o perfil de uma máquina real (limites, recursos, subgrupo, driver) para traduzir e emitir na nuvem como nela | `host_profile.py facts` e `docs/reference/host-*/host-facts.txt`; caso oculto com `EDEN_NATIVE_HOST_FACTS` (S16.33) | `tools/host-profile/` |
| Ler e mexer no zip de dumps | `shader_zip.py` (`extract`, `add`, `drop`, `check`) | `tools/dumps/` |
| Ler o cache de pipelines do emulador (`vulkan.bin`): chaves, estágios juntos, ambiente de cada programa; extrair os programas como dumps | `pipeline_cache.py` (`list`, `summary`, `extract`; S16.33) | `tools/dumps/` |
| Rodar casos do tradutor e do IR sem o emulador | `ir_suite.sh '<filtro>'` (stub de log; `TranslateProgram` não liga por `Settings::values`; objetos com identidade de build, `build_identity.sh`, compartilhada com `native-mesh-harness/run.sh`; prova em `build_identity_tests.sh`, R1-B2) | `tools/native-shader-harness/` |
| Emitir SPIR-V com o backend real e validar | harnesses com o Sirit: `native-hmma-harness`, `native-mesh-harness`, `native-interpolation-harness` | `tools/` |
| Conjunto de intervalos (inserir, apagar, intersectar) | `Common::RangeSet` (`boost::icl`; `Intersects` é `lower_bound`, sem filtro por página); `Common::PageFilteredRangeSet` (CQ4: o mesmo conjunto com um bit por página na frente, exato por página; `Intersects` negativo sem a árvore) | `src/common/range_sets.h`, `.inc`; `src/common/page_filtered_range_set.h` |
| Faixas descartadas pelo cache de texturas e a cópia publicada para outras threads | `DiscardedRanges::Set`, `DiscardWatch::Publish`/`ObserveGpuRead` | `src/video_core/texture_cache/discarded_ranges.h`, `discard_watch.h` |
| Trecho contíguo GPU→dispositivo, com cache | `MemoryManager::DeviceContiguousSize` (128 trechos em `contiguous_runs`, `video_core/contiguous_run_cache.h`, `docs/speed-round.md` V8.3; `ContiguousChange` em `Map`, `MapSparse`, `Unmap`) e `mapping_generation` (`video_core/map_generation.h`: sobe na entrada e na saída dos três; protocolo do leitor no cabeçalho) | `src/video_core/memory_manager.h`, `.cpp` |
| Memória modificada pela GPU ou pela CPU, por página | `memory_tracker_base.h` e `word_manager.h`; `BufferCache::IsRegionGpuModified` (`gpu_modified_ranges`, um `PageFilteredRangeSet` desde o CQ4) | `src/video_core/buffer_cache/` |
| Tempo de cada thread da GPU e dos núcleos do jogo, sem as estatísticas | `Common::ThreadBudget` (`RegisterThread` por nome em `SetCurrentThreadName`, `SpinBegin`/`SpinEnd` nas bordas dos laços de espera, `Take`); `Common::ThreadBudgetView` (trabalho = CPU − giro em ms por quadro, "limited by", texto do overlay e do log) | `src/common/thread_budget.h`, `.cpp`, `thread_budget_view.h` |
| Estatísticas da thread de trás e do quadro | `BackStats` (`Enabled()`, `Stamp()`, `Add`), FrameStats (`frame_stats.h`), D2 a D5; níveis e grupos do relatório (`BackStatsSelection`) | `src/video_core/back_thread_stats.h`, `back_stats_selection.h`, `frame_stats.h`, `fence_wait_stats.h` |
| Escolha de comportamento com valor padrão, log e A/B | políticas L4 (`EDEN_POLICY`) | `src/core/policy_registry.h`; `docs/l4-policy-design.md` |
| Anel entre a frente e a trás da GPU | `GpuSplit` (`Reserve`, `Commit`, `Drain`, `WaitForBack`) | `src/video_core/gpu_split.h`, `.cpp` |
| Números de uma rodada do Windows | `perf_report.py` | `tools/perf-report/` |
| Dirigir o jogo em execução (entrada por quadro), print do quadro, tempos de quadro e log ao vivo, sem o usuário | servidor de depuração (`EDEN_NX2_DEBUG_SERVER`, porte do Lichii) e o adaptador `debug_mcp.py` (`--call` ou MCP; `wait_stable`, `quit`); roteiros até o ponto de medida como dado em `routes/`, tocados por `run_route.py`; injetor `EmulatedController::SetInputInjector`; quadros em `Core::g_nx2_present_count`; anel do log `Common::Log::ReadRing` | `src/core/debugger/nx2_debug_tools.h`; `tools/debug-server/`; `docs/debug-server.md` |
| Índice e regras dos logs guardados | `logs_index.py --check` | `tools/logs-index/` |
| Retenção dos logs (8 por jogo + histórico) | `logs_prune.py` | `tools/logs-prune/` |
| Perfil de CPU do Visual Studio em JSON | `diagsession_json.py` | `tools/diagsession-json/` |
| Quem espera quem numa captura ETL do kernel | `etl_ledger.py` | `tools/etl-ledger/` |
| Build do MSVC aproximado na nuvem | `msvc-check/run.sh` | `tools/msvc-check/` |
| Saber se uma mudança no JIT A64 (dynarmic x64) muda o resultado de código de jogo, ou aloca registrador depois de um salto já emitido | `jit_oracle.py` (diferencial contra o JIT de antes das otimizações, alocador instrumentado) | `tools/jit-oracle/` |
| Compilação do frontend Qt (`src/yuzu`) na nuvem, o que o `msvc-check` pula | `qt-check/run.sh` | `tools/qt-check/` |
| Portes de fork já levantados | a lista por item, com SHA | `docs/perf-ledger.md` 6 e 6.1; `docs/future-optimizations-plan.md` 9 |

## 2. Código nosso em `src/`, por pasta (gerado e conferido por `tools/code-index`)

A descrição vem do primeiro comentário do arquivo; quando ele não diz o que o arquivo é, a linha foi completada à mão.


### `src/common/`

| Arquivo | O que é |
| --- | --- |
| `src/common/page_filtered_range_set.h` | CQ4 (perf-ledger.md 9.2): `Common::RangeSet` com um bit por página de 4 KiB na frente; `Intersects` negativo sem a árvore; puro |
| `src/common/log_budget.h` | Smell-D4: limitador de log por partida (primeiras N e potências de dois); puro |
| `src/common/overlay_figures.h` | cauda 60 s, 1% low, assentado, colunas do painel de políticas; puro |
| `src/common/thread_budget.h`, `src/common/thread_budget.cpp` | linhas de thread do overlay: registro por nome, giro carimbado nas bordas da espera, fração de CPU por `Take` (porte próprio do `frame_budget` do Fritchii) |
| `src/common/thread_budget_view.h` | linhas de thread do overlay: amostra → ms por quadro, trabalho = CPU − giro, "limited by", texto do overlay e do `[ThreadBudget]`; puro |
| `src/common/policy.h` | L4: tipos comuns das políticas (fronteira de aplicação, origem do valor, nível de log); base de `core/policy_registry.h` |
| `src/common/spin_recursive_mutex.h` | `Common::SpinRecursiveMutex`: mutex recursivo com spin adaptativo curto (MWAITX/pause) antes de fallback em `std::recursive_mutex` para locks quentes de cache |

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
| `src/core/hle/service/am/service/native_video_input_queue.h` | Pure input packet hold/release queue for the native video decoder (defers decode until codec selection and holds refused packets without dropping them) |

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
| `src/shader_recompiler/frontend/ampere/lowering/context.h` | The state of the native lowering: `Lowering::Program` (one pass of `LowerToMaxwellPass`; `Fail`, `Finish`) and `Lowering::Context` (one native instruction: `insn`, remapped `opcode`, `predicate`, deferred refusals; `Reg(bit)`, the checked accessor of a native register field, S16.28) with the helpers the forms share; `LoweredProgram`, `BarrierMode`, `HandlerEntry`; S16.2, S16.8.1 |
| `src/shader_recompiler/frontend/ampere/lowering/control_branch.h` | The branch and exit family of the native lowering: BRA/BSSY B0/BSYNC B0 0x947/0x945/0x941, BRX/BRXU 0x949/0x958, EXIT 0x94d, discard 0x95b, the verified trap 0x95c, NOP 0x918, BAR.SYNC 0xb1d, WARPSYNC 0x348, listed in `ControlBranchHandlers` |
| `src/shader_recompiler/frontend/ampere/lowering/control_scope.h` | The scope, warp sync, call and return family of the native lowering: BREAK 0x942, full-mask WARPSYNC 0x948, CALL.REL.NOINC 0x944 and RET.REL.NODEC 0x950, listed in `ControlScopeHandlers` |
| `src/shader_recompiler/frontend/ampere/lowering/dispatch.h` | The dispatch table of the native lowering: `Lowering::Handlers[opcode]` (after the uniform remapping) is the family function of a form moved out of the switch of `LowerToMaxwellPass`, or null; per opcode, the bits a native instruction may set (`KnownBitsOf`) and the declared forms (`HandlerEntry::forms`); S16.2, S16.12 |
| `src/shader_recompiler/frontend/ampere/lowering/encodings.h` | The Maxwell encodings the native lowering (`lower_to_maxwell.h`) writes, by maxwell.inc name (`MaxwellOp::IAddRegister`; `Pt`: guard PT), Smell-D9 step 1, S16.2 |
| `src/shader_recompiler/frontend/ampere/lowering/float.h` | The single-precision float and conversion family of the native lowering: FADD, FMUL, FFMA, FMNMX, FSET, MUFU 0x308/0xb08/0xd08, FRND 0x307/0xb07, FSWZADD 0x822, F2F 0x304, F2I 0x305/0xb05/0xd05/0x311, I2F 0x306/0x312/0x906, I2FP 0x245/0xa45/0xc45/0x845, listed in `FloatHandlers` |
| `src/shader_recompiler/frontend/ampere/lowering/flow.h` | The flow helpers of the native lowering, moved from lambdas of `LowerToMaxwellPass`: `BranchesTo`, `BranchesThroughExclusivePathTo`, `WritesLink`, `EnteredFromOutside` (questions about the native code around a barrier, call or return form) and `ScanCancellationParentScopes(Program&)` (the scopes a BREAK cancels into); S16.10 |
| `src/shader_recompiler/frontend/ampere/lowering/half.h` | The half-precision family of the native lowering: HADD2 0x230/0x430/0x630, HMUL2 0x232/0x832/0xa32, HFMA2 0x231/0x431/0x631/0x831/0xa31, HSETP2 0x234/0x434, HSET2 0x233/0x433/0x633, HMNMX2 0x240/0x840, F2FP 0x23e/0xa3e, listed in `HalfHandlers` |
| `src/shader_recompiler/frontend/ampere/lowering/integer.h` | The vector integer add, address and logic family of the native lowering: IADD3 0x210/0x810/0xa10/0xc10, LEA 0xa11 and 0x211/0x811/0xc11, LOP3 0x212/0x812/0xa12/0xc12, IMNMX 0x217/0x817/0xa17/0xc17, IABS 0x213/0xa13/0xc13, SEL/FSEL 0x207/0x807/0xa07/0xc07/0x208/0x808/0xa08, listed in `IntegerHandlers`; also the uniform 0x290/0x890, 0x291/0x891, 0x292/0x892 the driver remaps to them |
| `src/shader_recompiler/frontend/ampere/lowering/matrix.h` | The matrix family of the native lowering: MOVM 0x23a, LDSM 0x83b and HMMA.F16 0x23c, built from warp shuffles, listed in `MatrixHandlers` |
| `src/shader_recompiler/frontend/ampere/lowering/memory.h` | The memory family of the native lowering: LDC 0xb82, ULDC 0xab9/0xabb, shared 0x388/0x984/0x988, LDG 0x381/0x981, STG 0x386/0x986, local 0x387/0x983, LDGSTS 0xfae with 0x9af and 0x91a, RED 0x98e, ATOMS 0xf8c/0x38c, ATOMG 0x3a8/0x9a8, MEMBAR 0x992, ERRBAR 0x9ab, listed in `MemoryHandlers` |
| `src/shader_recompiler/frontend/ampere/lowering/multiply.h` | The integer multiply family of the native lowering: IMAD 0x224, 0x424/0x624, 0x824, 0xa24, 0xc24/0xe24, the wide and high multiplies 0x225/0x227/0x625/0x825, 0xa27, 0x827 and the uniform UIMAD.WIDE 0x2a5, IDP 0x226, listed in `MultiplyHandlers`; also reached by the uniform 0x2a4, 0x4a4, 0x8a4, 0x8a5 the driver remaps |
| `src/shader_recompiler/frontend/ampere/lowering/predicate.h` | The compare and predicate family of the native lowering: ISETP/FSETP 0x20b/0x80b/0xa0b/0xc0b/0x20c/0x80c/0xa0c/0xc0c, PLOP3 0x81c and the uniform UPLOP3 AND 0x89c, P2R 0x803, R2P 0x804 and UP2UR 0x883, listed in `PredicateHandlers` |
| `src/shader_recompiler/frontend/ampere/lowering/registers.h` | The Maxwell registers the native lowering reserves, by name: `ScratchA`..`ScratchE` (R250-R254), `ExtendedScratch0`..`9` (R240-R249), `UniformBankBase` (R216, UR0), `SavedVectorPredicates` (R238), `UniformPredicates` (R239), `SavedGuardPredicate` (= `ScratchD`); Smell-D9 step 2, S16.2 |
| `src/shader_recompiler/frontend/ampere/lowering/operands.h` | The register operands of each form of the native lowering, declared once (`RegisterOperand`, `Registers`), set on each `HandlerEntry::registers` and joined by opcode in `dispatch.h` (`RegistersOf`); `RequiresShadow` and `PrepareRegisterPressure` come from it; S16.20.2 guard 1, S16.28 |
| `src/shader_recompiler/frontend/ampere/lowering/scan.h` | `Lowering::ScanRegisterReserve(Program&)`: the scan of the native lowering before its loop that sets the register reserve (uniform bank use and lowest mapped register, async copy, matrix, signed wide multiply; `register_limit`, `reserved_register`) |
| `src/shader_recompiler/frontend/ampere/lowering/shift.h` | The shift family of the native lowering (the pilot of S16.8.1): SHF 0x219/0xa19/0xc19, 0x419, 0x819 and the uniform USHF 0x299, 0x899, 0x499, one function per form (`Lowering::Outcome f(Context&)`), listed in `ShiftHandlers` |
| `src/shader_recompiler/frontend/ampere/lowering/texture_fetch.h` | The texture fetch, gather, query and surface family of the native lowering: TLD4 0xb63/0xf63, TLD 0xb66/0xf66, TXQ 0x370/0xb6f, TMML 0xb69, SULD 0xb97, SUST 0xb9b, listed in `TextureFetchHandlers` |
| `src/shader_recompiler/frontend/ampere/lowering/texture_sample.h` | The texture sample family of the native lowering: TEX 0xb60, the bindless cube sample 0x361, the uniform-handle sample 0xf60 and TXD 0xb6c, listed in `TextureSampleHandlers` |
| `src/shader_recompiler/frontend/ampere/lowering/uniform.h` | The uniform compare and select family of the native lowering: UISETP 0x28c/0x88c and USEL 0x287/0x887, the forms that swap the uniform predicate bank themselves, listed in `UniformHandlers`; the remapped 0x290/0x292/0x890/0x892 stay with the vector IADD3/LOP3 forms |
| `src/shader_recompiler/frontend/ampere/lowering/warp.h` | The warp family of the native lowering: VOTE 0x806, VOTEU 0x886, R2UR 0x3c2, SHFL 0xf89/0x989/0x589, MATCH 0x3a1, REDUX 0x3c4, listed in `WarpHandlers` |

### `src/shader_recompiler/`

| Arquivo | O que é |
| --- | --- |
| `src/shader_recompiler/ir_opt/global_memory/storage_info.h` | R7 (`docs/architecture-plan.md` 12.6.7): the types `GlobalMemoryToStorageBufferPass` and its three units share while it collects a program's storage buffers (`StorageBufferAddr`, `StorageInst`, `TrackResult`, `DynamicLeaf`, `PendingAccess`, `StorageInfo`), moved without change from the pass |
| `src/shader_recompiler/ir_opt/global_memory/address_tracking.h`, `src/shader_recompiler/ir_opt/global_memory/address_tracking.cpp` | R7, unit 1 of the storage buffer pass: the low address of a global access (`LowAddrInfo`, `TrackLowAddress`), the pointer search with and without the NVN bias (`Bias`, `Track`) and `CollectStorageBuffers`; also the instruction forms of `IsGlobalMemory` and `IsGlobalMemoryWrite` |
| `src/shader_recompiler/ir_opt/global_memory/pointer_tables.h`, `src/shader_recompiler/ir_opt/global_memory/pointer_tables.cpp` | R7, unit 2: pointer arrays and tables, phases 1 and 2 of M17 (`TableEntryCandidate`, `CollectPointerSlots`, `DynamicTableEntries`, `BindPhaseTwoCandidates`) and the storage buffer budget of a stage (`StorageBufferLimit`); `docs/gpu-contract-inventory.md` 7.9.42, 7.9.46, 7.9.48 |
| `src/shader_recompiler/ir_opt/global_memory/store_extent_prover.h`, `src/shader_recompiler/ir_opt/global_memory/store_extent_prover.cpp` | R7, unit 3: the proven write extent of each storage buffer (`BufferWriteProof`, `ProveWriteExtents`); `docs/gpu-contract-inventory.md` 7.9.26; direct case `[store-extent]` of `native_shader.cpp` |
| `src/shader_recompiler/ir_opt/global_memory_opcodes.h` | R2 (`docs/architecture-plan.md` 12.6): the one table of the IR's global memory opcodes (`ROWS`: global opcode, storage pair, kind load/write/atomic, write width) and the functions the storage buffer pass reads from it (`Find`, `GlobalToStorage`, ...); a `static_assert` fails when an opcode of `opcodes.inc` named `...Global...` has no row or a row does not fit its name |
| `src/shader_recompiler/byte_addressed_image.h` | Pure classification and coordinate conversion for Switch 2 byte-addressed B32 storage images (SUST.D.BA / SULD.D.BA) |
| `src/shader_recompiler/degradation.h` | R4 (`docs/architecture-plan.md` 12.6): the one list of what the shader translation gives up (`SHADER_DEGRADATIONS`: name, severity, mirrored or not, description), the `Degradation` enum, `DEGRADATIONS`, and the per-program counters `Degradations` (`Shader::Info::degradations`), recorded through `EmitContext::Degrade`; said once per program by `VideoCommon::NoteProgramDegradations` |
| `src/shader_recompiler/index_program.h` | A record index computed for each draw (docs/native-shader-gaps.md S13.25 and S13.28). The expression of the index of a |
| `src/shader_recompiler/translation_revision.h` | the two revisions both shader caches share and their bump history: `RECORD_REVISION` (what a cached record means; each `CACHE_VERSION` is its `CACHE_VERSION_BASE` plus it) and `TRANSLATION_REVISION` (what is computed from a record; keeps the caches); `fingerprint.sh check` fails when lowering or translation changed without the bump (`docs/architecture-plan.md` 12.6, R1) |

### `src/tests/common/`

| Arquivo | O que é |
| --- | --- |
| `src/tests/common/page_filtered_range_set.cpp` | testes do `PageFilteredRangeSet` contra o `RangeSet` puro (`[page-filtered-range-set]`; `cq-harness`) |
| `src/tests/common/sparse_large_vector.cpp` | game-notes.md G1: regions and `ZeroRegion` |
| `src/tests/common/overlay_figures.cpp` | testes de `overlay_figures.h` (`[overlay]`) |
| `src/tests/common/thread_budget.cpp` | testes das linhas de thread (`[threads]`): a conta pura e, no Linux, threads reais (`overlay-figures-harness`) |
| `src/tests/common/log_budget.cpp` | testes do `LogBudget` (`[log-budget]`; compila sozinho com Catch2) |
| `src/tests/common/policy.cpp` | testes das políticas L4 (`policy-harness`) |
| `src/tests/common/policy_legacy_l4.h` | Frozen oracle from e4b5fd4. Never used by production or updated with its parsers. |
| `src/tests/common/policy_session_peer.cpp` | A second translation unit must observe the same object, not just equal defaults. |
| `src/tests/common/policy_session_peer.h` | acesso de teste ao estado da sessão de políticas (snapshot), para os testes de `policy.cpp` |
| `src/tests/common/wall_clock.cpp` | 19.1: leitura do `CNTPCT` do jogo sem cerca (`[wall-clock]`, `wall-clock-harness`) |

### `src/tests/core/`

| Arquivo | O que é |
| --- | --- |
| `src/tests/core/address_arbiter_contract.cpp` | testes do K1 (`[k1-kernel]`, opt-in) |
| `src/tests/core/address_arbiter_kernel.cpp` | Explicit opt-in: initializes guest kernel memory and real timers, without loading a game. |
| `src/tests/core/address_arbiter_wrappers.cpp` | ifdef K1_WRAPPER_EXTRACT |
| `src/tests/core/dynarmic_x64_codegen.cpp` | regressões de codegen x64 do Dynarmic (spills com desvio aberto em `EmitVAddrLookup`/`UCVTF`, `EmitAdd` `carry_in=1`, `SharedCode` 64 MiB; `[core][dynarmic]`) |
| `src/tests/core/native_video_codec_name.cpp` | testes do nome do codec no `Configure` do decodificador nativo (`native-video-name-harness`) |
| `src/tests/core/nx2_sysmix_ring.cpp` | O1c (docs/ocarina-plan.md): the pure parts of the Switch 2 sound mixer and virtual device services. The service objects |

### `src/tests/video_core/`

| Arquivo | O que é |
| --- | --- |
| `src/tests/video_core/alias_cover.cpp` | D1 (docs/ocarina-walk-design.md 9.2) and the upload decision of P-2a (same doc, 39 and 41.2) against the real video_core/texture_cache/alias_cover.h. |
| `src/tests/video_core/cbuf_array_read.cpp` | S18.9: `cbuf_array_read.h` by value (`[cbuf-array-read]`, clear-cover-harness). |
| `src/tests/video_core/clear_cover.cpp` | "The clear covers the image" and "the range lies inside": the two pure decisions of |
| `src/tests/video_core/contiguous_run_cache.cpp` | V8.3 (docs/speed-round.md): o memo do tamanho contíguo contra o `contiguous_run_cache.h` real, com threads (`[contiguous-run]`, `frame-stats-harness`; mutações em `contiguous-run-mutants.sh`) |
| `src/tests/video_core/compute_write_order.cpp` | S16.44: as receitas e o bit pendente de `renderer_vulkan/compute_write_order.h` (`[policy-pure]`, `policy-harness`) |
| `src/tests/video_core/command_list_diag.cpp` | testes do diagnóstico `EDEN_LIST_DIAG=cmd` (`[cmd-diag]`, `command-list-harness`) |
| `src/tests/video_core/depth_color_conversion.cpp` | Every depth/colour view pair and the A8B8G8R8 views of an X8_D24 alias, against the real header (`ir_suite.sh`, `NATIVE_IR_TEST`). |
| `src/tests/video_core/descriptor_table.cpp` | V2.1 (docs/speed-round.md): o `Invalidate` preguiçoso do `texture_cache/descriptor_table.h` real contra uma cópia congelada da classe que limpava na hora, em sequências aleatórias de `Read`, escrita na memória, `Invalidate` e `Synchronize` (`[descriptor-table]`; `cq-harness`) |
| `src/tests/video_core/quiet_pages.cpp` | 20.1 (ID): o mapa de bits quietos e o protocolo da época de `quiet_pages.h` (`[quiet-pages]`, `frame-stats-harness`; TSan) |
| `src/tests/video_core/draw_shortcuts.cpp` | 18.2: decisões e linhas de `draw_shortcuts.h` (`[draw-shortcuts]`, `frame-stats-harness`) |
| `src/tests/video_core/ring_shortcuts.cpp` | 23: `ring_shortcuts.h` (`[ring-shortcuts]`, `frame-stats-harness`) |
| `src/tests/video_core/discarded_ranges.cpp` | The record of the images discarded without a download and the question an alarm asks of it |
| `src/tests/video_core/superseded_target.cpp`, `src/tests/video_core/collector_budget.cpp` | 7.10.37 (`clear-cover-harness`) |
| `src/tests/video_core/video_memory_census.cpp` | 7.10.38, VM-0 (`clear-cover-harness`) |
| `src/tests/video_core/download_staging.cpp` | teste do staging de download: espera e invalida antes da leitura da CPU (`[download]`) |
| `src/tests/video_core/draw_path_stats.cpp` | V10.3 (docs/speed-round.md): os acumuladores e as linhas da medida do caminho do draw contra o `draw_path_stats.h` real (`[draw-path-stats]`, `frame-stats-harness`; mutações em `draw-path-mutants.sh`) |
| `src/tests/video_core/draw_end_outcomes.cpp` | D4 (docs/ocarina-walk-design.md 30 and 31) against the real video_core/draw_end_outcomes.h. |
| `src/tests/video_core/fence_manager_deferred.cpp` | 7.5.11 B2: FenceManager::SignalFenceCoalescedDeferred, the REAL video_core/fence_manager.h with stand-ins for the |
| `src/tests/video_core/fence_shutdown.cpp` | teste do desligamento do gerenciador de fences sem notificação perdida (`[fence-shutdown]`) |
| `src/tests/video_core/forced_wait_slice.cpp` | NAF-M (`clear-cover-harness`) against the real video_core/forced_wait_slice.h (the SP-T-M parts were removed, 32.134). |
| `src/tests/video_core/fence_wait_stats.cpp` | D5 (docs/ocarina-walk-design.md 30 and 31) against the real video_core/fence_wait_stats.h. |
| `src/tests/video_core/framebuffer_view_index.cpp` | Testes do `FramebufferViewIndex` (índice reverso view -> framebuffers em cache e reciclagem de slots) contra o header real. |
| `src/tests/video_core/frame_stats.cpp` | Tests of video_core/frame_stats.h (docs/frame-stats-design.md 8.9). T1..T27 follow that |
| `src/tests/video_core/frame_stats_setting.cpp` | The FrameStats window option from the configuration file to the session's window (docs/ocarina-walk-design.md 21 and |
| `src/tests/video_core/list_page_copies.cpp` | uma regra por caminho de mutação, uso da cópia, aposentadoria, guarda de tick e o segundo leitor (tabela de handles, HT1) de `list_page_copies.h` (`gpu-written-lists-harness`) |
| `src/video_core/buffer_cache/guest_write_notice.h`, `src/tests/video_core/guest_write_notice.cpp` | aviso por segmento mapeado de uma escrita do guest feita por trás dos bits sujos da CPU (download de textura, `remap_const`), BC3-B7 (`gpu-written-lists-harness`) |
| `tools/gpu-written-lists-harness/keep_sites.py` | confere por texto a chamada do aviso no `NoteDirectGuestWrite` do rasterizador (BC3-B7), com autoteste que remove cada uma; download de textura e `remap_const` rodam extraídos em `cache_hooks.cpp` (32.109) |
| `src/tests/video_core/gpu_written_list.cpp` | composição de 15.13 passo 5(c) contra oráculo por byte (`gpu-written-lists-harness`) |
| `src/tests/video_core/gpu_written_list_indirect.cpp` | SL-5: tipos de entrada e motivos de queda de `gpu_written_list_indirect.h`, e a decisão do draw na trás (`DrawSlot`, `CheckDraw`, `ResolveWord`) (`gpu-written-lists-harness`) |
| `src/tests/video_core/gpu_written_list_indirect_front.cpp` | SL-5: marcadores, tabela de slots, execução marcada contra o interpretador real em macros aleatórias, `ComputeFront` e `DrawFront` com motor substituto (`gpu-written-lists-harness`) |
| `src/tests/video_core/gpu_written_registry.cpp` | registro de 15.25 com o `RangeSet` real e as sequências de 15.21, 15.24, CL-D6 e 15.34 (retirada pela escrita da CPU, 15.36) num modelo do cache com o `PlanNativeStorageUse` real (`gpu-written-lists-harness`) |
| `src/tests/video_core/gpu_wait_origins.cpp` | GW: contadores e linha (`[gpu-wait-origins]`, `frame-stats-harness`) |
| `src/tests/video_core/gpu_written_pages.cpp` | bits de página e memo (`gpu-written-lists-harness`) |
| `src/tests/video_core/held_write_answer.cpp` | `PlanHeldWrite`, `CollectsWithoutLock`, `NoteCollected` e o recheck (`policy-harness`) |
| `src/tests/video_core/gpu_timestamp.cpp` | docs/ocarina-walk-design.md 9.1 (P-1): the GPU timestamp of reports, against the real |
| `src/tests/video_core/health.cpp` | R5 (docs/architecture-plan.md 12.6.6): the [Health] block text (`FormatHealth`), the session reset, the program ledger (a hash once per session), the two forms of `StorageBufferSize` (fallback note only in the fallback branch), the native null reasons and the texture entry reasons (`[health]`; `NATIVE_IR_TEST=health.cpp ir_suite.sh`) |
| `src/tests/video_core/hmma_spirv_interpreter.h` | Test-only interpreter of the ACTUAL software HMMA function emitted by Sirit. No HMMA algorithm is implemented here: |
| `src/tests/video_core/macro_read_sim.cpp` | MD-0: simulação e linha (`[macro-read-sim]`) |
| `src/tests/video_core/macro_read_md.cpp` | MD: mecanismo e `Tracker` contra um modelo (`[macro-read-md]`, `frame-stats-harness`) |
| `src/tests/video_core/macro_effects.cpp` | `macro_effects.h` contra o interpretador (`[macro-effects]`) |
| `src/tests/video_core/macro_on_back.cpp` | modelo contra uma thread (`[macro-on-back]`) |
| `src/tests/video_core/mesh_draw.cpp` | B4 step 7 (docs/native-shader-gaps.md S15.44, S15-D15): video_core/mesh_draw.h, the pipeline and draw refusals of |
| `src/tests/video_core/mesh_state.cpp` | B4 step 6 (docs/native-shader-gaps.md S15.37 S15-B4, S15.44): video_core/mesh_state.h, the copy of the mesh state |
| `src/tests/video_core/mesh_stats.cpp` | B4 step 8 (docs/native-shader-gaps.md S15.44): video_core/mesh_stats.h, the [Mesh] line. tools/mesh-state-harness |
| `src/tests/video_core/native_hmma.cpp` | testes do HMMA compacto executando o SPIR-V emitido (`[native-hmma]`, `native-hmma-harness`) |
| `src/tests/video_core/native_mesh.cpp` | B4 step 5 (docs/native-shader-gaps.md S15.44, closed in S15.48): SPIR-V emission of task and mesh programs, read |
| `src/tests/video_core/native_acquire_fences.cpp` | V1, V9 (`policy-harness`) |
| `src/tests/video_core/native_shader_captured.cpp` | o caso oculto dos dumps (`[.native-shader-captured]`, host da NVIDIA do usuário ou `EDEN_NATIVE_HOST_FACTS`; S16.33, `[.host-facts]`); `LoadDumpedCode`, `ReadDumpEnv`, `DumpedGraphicsEnvironment`, `[shader-dump-env]` (Smell-D12) |
| `src/tests/video_core/native_shader_environment.h` | `EmptyEnvironment`, o ambiente comum dos casos do tradutor nativo (`native_shader.cpp` e `native_shader_captured.cpp`) |
| `src/tests/video_core/pipeline_cache_owner.cpp` | V3.1 item 4 (docs/speed-round.md): a decisão e a linha de log de `renderer_vulkan/pipeline_cache_owner.h` (`[policy-pure]`, `policy-harness`) |
| `src/tests/video_core/query_publication.cpp` | 7.5.13: the publication sections of the query cache (video_core/query_cache/query_publication.h, the code |
| `src/tests/video_core/query_segments.cpp` | testes dos segmentos de oclusão (7.5, `query-segments-harness`) |
| `src/tests/video_core/query_segments_cases.h` | Scenarios of the occlusion packet (inventory 7.5.47) shared by the CPU test (query_segments.cpp) and the harness that |
| `src/tests/video_core/front_instance_loop.cpp` | C-2: o rastreador de laço de instância da frente contra uma réplica da máquina de modos de draw da trás, em fluxos aleatórios com e sem as escritas puladas (`[front-instance-loop]`; `cq-harness`) |
| `src/tests/video_core/shader_degradations.cpp` | R4: the degradation list (names, severities, mirrored fields, the line's text) and, per entry, a minimal program through the real passes or the real SPIR-V backend whose counter says how many times the path was taken, with a control at zero (`[degradations]`; `NATIVE_IR_TEST=shader_degradations.cpp NATIVE_IR_BACKEND_OBJ=<mesh out>/obj ir_suite.sh`) |
| `src/tests/video_core/shader_build_stats.cpp` | V4.3 (docs/speed-round.md): as linhas `[Shaders]` e `Shader builds:` contra o `shader_build_stats.h` real (`[shader-build-stats]`, `frame-stats-harness`) |
| `src/tests/video_core/pipeline_cache_compaction.cpp` | V7.2 item 3 (docs/speed-round.md): o plano de compactação do cache de pipelines contra o `pipeline_cache_compaction.h` real (`[pipeline-cache-compaction]`, `frame-stats-harness`; mutações em `compaction-mutants.sh`) |
| `src/tests/video_core/pipeline_key_registers.cpp` | 18.2 item 1: a tabela de registradores da chave do pipeline contra o `pipeline_key_registers.h` real (`[pipeline-key]`, `pipeline-key-harness`) |
| `src/tests/video_core/global_memory_opcodes.cpp` | R2: the global memory table against frozen copies of the four `switch` of the storage buffer pass and of its `Replace` (51133b6a), for every opcode; every `...Global...` opcode with its row and storage pair; `MayHaveSideEffects` against the write and atomic rows (`[global-memory-opcodes]`; `NATIVE_IR_TEST=global_memory_opcodes.cpp ir_suite.sh`) |
| `src/tests/video_core/front_method_class.cpp` | CQ5: a tabela contra os dois `switch` que substituiu (`[front-method-class]`; `cq-harness`) |
| `src/tests/video_core/front_sim_note.cpp` | MD: anotação da frente por método 3D (`[front-sim-note]`, `cq-harness`) |
| `src/tests/video_core/register_write_stats.cpp` | D3 (docs/ocarina-walk-design.md 9.3) against the real video_core/register_write_stats.h. |
| `src/tests/video_core/staging_invalidate.cpp` | Inventory 7.7.4/7.7.5: the immutable invalidation descriptor and InvalidateForRead are the production |
| `src/tests/video_core/unified_memory_eligibility.cpp` | UM-1: a decisão por motivo, a tabela de páginas e a linha (`[um-eligibility]`, `frame-stats-harness`) |
| `src/tests/video_core/upload_reorder.cpp` | T4.2: the upload reordering against the usage tracker (docs/t4-coherence-fix-plan.md, 10.5 and 10.5.13). |
| `src/tests/video_core/texture_entry_image.cpp` | DC3-F1 (docs/critical-path-study.md 10.171 item 3): o cabeçalho de vista e o endereço da imagem que o cache de texturas e o dispatch postado leem de uma entrada TIC (`TextureViewHeader`, `TextureImageAddress` de `image_info.h`; `[texture-entry-image]`; `cq-harness`) |
| `src/tests/video_core/view_descriptor_index.cpp` | V2.1 (docs/speed-round.md): o `view_descriptor_index.h` real contra a varredura congelada que ele substitui, em sequências aleatórias de entrada no mapa, remoção de views com reuso de id, criação e remoção de canal (`[view-descriptor-index]`; `cq-harness`) |
| `src/tests/video_core/work_outcomes.cpp` | testes da classificação dos resultados de trabalho (`[work-outcomes]`) |


### `src/tests/video_core/native_lowering/`

| Arquivo | O que é |
| --- | --- |
| `src/tests/video_core/native_lowering/form_bits.cpp` | Cases of the unknown-bit check of the native lowering (`[native-lowering]`; S16.12, S16.13): each S16.9 M4 form accepted and refused with one ignored bit flipped; the declared forms, family by family |
| `src/tests/video_core/native_lowering/register_operands.cpp` | Cases of the declared register operands of the native lowering (`[native-register-operands]`; S16.20.2 guard 1, S16.28): `Context::Reg`, declared and refused fields, uniform mirrors of a remapped opcode |
| `src/tests/video_core/native_lowering/scratch_collision.h` | Test only (S16.2, S16-D2): the native lowering's scratch collision checker. `EffectOf` (registers a Maxwell word reads and writes), `ReadsOperandAfterWrite` (the seed check of `ClobbersOperand`), `CheckLowered`/`LowerAndCheck`; `NativeRegisters`/`NativeOperands` (S16.28) |
| `src/tests/video_core/native_lowering/scratch_collision.cpp` | Cases of the checker (`[native-lowering]`): finds each collision kind in a built sequence, finds nothing in real shift forms with operands just below the reserve; builds with `g++ -I src ... -lCatch2Main -lCatch2` |
### `src/video_core/buffer_cache/`

| Arquivo | O que é |
| --- | --- |
| `src/video_core/buffer_cache/buffer_cache_mutex.h` | `BufferCacheMutex` (critical-path-study.md 10.143 BW1): o tipo de `buffer_cache.mutex`, o mutex recursivo com os ganchos da tomada e da soltura mais externas do guardião dos estados de escrita; sem guardião, um teste de ponteiro; harness: `memory-tracker-harness` |
| `src/video_core/buffer_cache/buffer_write_states.h` | `BufferWriteStates` (estado de 2 bits por página: ask, clean, claimed, quiet; anéis SPSC de 512 páginas por núcleo convidado), `ClassifyBufferPage` (10.143 com BW-B1), `BufferWriteStateKeeper` (revoga, dobra e põe na soltura), `CompareWriteStates` (BW2 `verify`) e o protocolo puro de duas fases + fronteira na mesma lista do BW3 (`Bw3TryDeferBeforeStore`, `Bw3CompletePhase2A`, `Bw3DrainPhase2B`, `Bw3ConsumerState`); puro; harness: `memory-tracker-harness` `[buffer-write-states]` |
| `src/video_core/buffer_cache/binding_memo.h` | CQ2 (docs/gpu-contract-inventory.md 7.9.37): the memo of one binding position (key compared whole, value kept), the keys of the native storage, storage resolution and uniform memos, the effects record of a native storage binding and the mismatch totals of the verification |
| `src/video_core/buffer_cache/compute_storage_mask.h` | M17 fase 2, etapa B (docs/gpu-contract-inventory.md 7.9.50): `ComputeStorageMask`, as máscaras de 128 bits (dois `u64`) dos storage buffers de compute e `NoteWideComputeStorage`, a conta de um dispatch com mais de 32 storage buffers para a linha `Native storage bindings`; harness: `storage-cache-harness` |
| `src/video_core/buffer_cache/cache_buffer_size.h` | faixa de alocação de buffer do cache conferida contra estouro (`CheckedCacheBufferRange`), para a alocação e a união de sobreposições |
| `src/video_core/buffer_cache/list_page_copies.h` | `Table<Staging>` das cópias de produtor das páginas de lista (draw-path-plan.md 32.42 LW-2): `NoteMutation` por `MutationKind` e `Reader` (lista, tabela de handles), `Register`, `RecordCopy`, `CanUseCopy`, `CollectRetireable`, `TickSubmitted`; puro |
| `src/video_core/buffer_cache/gpu_written_registry.h` | `GpuWrittenRegistry` (gpu-produced-data-plan.md 15.25): bits e proveniência pela marca, páginas de lista; `RetireCpuWrite` (15.36); puro |
| `src/video_core/buffer_cache/held_write_mirror.h` | `HeldWriteMirror` (draw-path-plan.md 11): bits sem trava da resposta "segurada"; o recheck de LW-B1 com fence (10.65.1) |
| `src/video_core/buffer_cache/table_entry.h` | M17 fase 1 (docs/gpu-contract-inventory.md 7.9.42): a resolução pura de uma entrada de tabela de ponteiros na ligação de storage (`ResolveTableEntry`) e `NO_TABLE_ENTRY` |
| `src/video_core/buffer_cache/upload_reorder_flow.h` | The upload reordering flow (docs/t4-coherence-fix-plan.md, 10.5.7 and 10.5.13), taken out of the Vulkan and BufferCache code so |
| `src/video_core/buffer_cache/volatile_pages.h` | critical-path-study.md 10.113, throwaway ceiling experiment (`EDEN_VOLATILE_PAGES=1`): table of the pages that reach `OnCPUWrite`'s lock often; the volatile ones stay CPU-modified after upload (`WordManager::ForEachModifiedRange`); no test (throwaway) |
| `src/video_core/buffer_cache/write_page_census.h` | critical-path-study.md 10.110, statistics only: table of the 4 KiB pages the guest writes of `OnCPUWrite` touch, by batch (steady pages and their share of the calls); pure, no test (throwaway measurement) |
| `src/video_core/buffer_cache/uniform_pool_state.h` | P2-A (`critical-path-study.md` 10.245, 10.247, 10.248): máquina de estados pura entre ticks do `UniformPool` (`uniform_keep_reuse=pool\|pool-verify`, chunks 4 × 4 MiB guardados por `IsFree`, 256 × 2 vias sobre `UniformKeepPages(kSlots=512)`, cache de `NativeRootTables` por `{owner, bank, generation, size}`) e predicados de bind (`[uniform-pool-p2a]` em `guest_write_notice.cpp`) |

### `src/video_core/`

| Arquivo | O que é |
| --- | --- |
| `src/video_core/back_stats_selection.h` | Which lines of the statistics report print (docs/back-thread-split-plan.md 3.29 and 3.30): the parser of `EDEN_BACK_THREAD_STATS` (levels, groups, `verify`; unknown parts kept for the error line), `Mode` and `Prints` (level, group or alarm); on or off stays `Core::StatsEnvEnabled`; pure |
| `src/video_core/composite_owner.h`, `src/tests/video_core/composite_owner.cpp` | 7.8: Composite contra o dono do TickWork; token emprestado no E2 |
| `src/video_core/diag_skip.h`, `src/tests/video_core/diag_skip.cpp` | 16.1: o que cada modo de `diag_skip` tira; puro (`policy-harness`) |
| `src/video_core/diag_ceiling.h`, `src/tests/video_core/diag_ceiling.cpp` | `critical-path-study.md` 10.4: qual envio `diag_ceiling=early-no-flush` deixa de fazer e conta; puro (`policy-harness`) |
| `src/video_core/feedback_barrier.h`, `src/tests/video_core/feedback_barrier.cpp` | Políticas `feedback_barrier` e `color_feedback`: amostrar depth/cor ligados encerra o pass; puro (`policy-harness`) |
| `src/video_core/e2_samples_budget.h`, `src/tests/video_core/e2_samples_budget.cpp`, `tools/frame-stats-harness/e2-samples-budget-mutants.py` | `critical-path-study.md` 10.37.2, 10.40 e 10.45: as partes puras do experimento `e2_samples_budget` (modos, a decisão de E e o bit que R segue, a recarga do E2-2b, trecho da linha `Render thread`); o caso adversarial contra o `Ledger` real (`frame-stats-harness`) |
| `src/core/read_trap_pages.h`, `src/tests/core/read_trap_pages.cpp` | `draw-path-plan.md` 32.182: páginas armadas do núcleo no `native_read_back=trap` e quando ele as protege (puro; `policy-harness`) |
| `src/core/landing_write_gate.h` | `critical-path-study.md` 10.224 (D1-B1): portão assimétrico que serializa escritas da CPU em `RasterizerCachedMemory` contra o pouso de downloads de leitura sem trava no caminho comum (puro; `policy-harness`, TSan em `read_downloads.cpp`) |
| `src/video_core/buffer_cache/read_downloads.h`, `src/tests/video_core/read_downloads.cpp` | `draw-path-plan.md` 32.186: as baixas de leitura em voo do `native_read_back=trap-async` (fila, reescrita da GPU, bytes substituídos, pouso; `LandGuarded`: pouso com as escritas da CPU ainda seguradas, `critical-path-study.md` 10.42; `LandObserved`, `CheckAfterLanding`: aplicação pendente e checagem pós-pouso, 10.47 e 10.50; puro; `policy-harness`) |
| `src/video_core/buffer_cache/fence_rewrites.h`, `src/tests/video_core/fence_rewrites.cpp` | `critical-path-study.md` 10.159 SB2-B2 (aceito em 10.163 seção 3): a escrita da GPU marcada sobre faixa com cópia de fence em voo, que o pouso não desmarca (`Set`: `NoteGpuWrite`, `Committed`, `Dropped`, `Landed`); usado em `BufferCache` `QueueDownload`, `CommitAsyncFlushesHigh`, `PopAsyncBuffers`, `ClearDownload`; puro; `policy-harness` |
| `src/video_core/buffer_cache/download_lots.h`, `src/tests/video_core/download_lots.cpp` | `critical-path-study.md` 10.152 SB2 (fundação, política `download_lots`), com 10.154 e SB2-B1 de 10.163 seção 3: os lotes de download por posição de pacote (`Ring`: lote pendente por vaga do anel de pacotes, dobra dos tocados antes da adição, subtração pelas duas regras, cometimento até a posição; `PlayingPosition`, `GoesPending`, `SubtractReach`); puro; `policy-harness` |
| `src/video_core/submit_in_packet.h`, `src/tests/video_core/submit_in_packet.cpp` | `critical-path-study.md` 10.152 SB3 (fundação, política `submit_in_packet`), com a condição de 10.159: a submissão da render dentro do pacote (`SubmitInPacket`, contada por motivo, sem publicar teto) e o registro de tick de gravação contra o carimbado (`TickRecord`, `RouteFor`, `Wait`: gravação aberta submete e espera o dispositivo; carimbo pelo teto) (puro; `policy-harness`) |
| `src/video_core/session_lifecycle.h`, `src/core/deferred_unmaps.h`, `src/tests/video_core/session_lifecycle.cpp`, `tools/frame-stats-harness/session-lifecycle-mutants.py` | `critical-path-study.md` 10.7.2 (E1 Parte A): o ciclo de vida da sessão com um dono (`SessionLifecycle::Current()`, estados `Idle` → `Running` → 4 fases → `Stopped`, `Shutdown` idempotente, tempos e descartes por fase, `violations`) e o registro dos ganchos (`SessionHooks`: `draw_thread`, `stream_write`, `front_drain`, `flush_carried`, `render_pages`); o teste cobre também `SyncpointManager::CancelWaits`/`ClearPendingActions`/`FlushHostActions` e os IDs estáveis das ações (10.20) reais; 10.19: a janela de adiamento dos desmapeamentos (Fase 1 até o dreno pós-Fase 4) e a fila `DeferredUnmapQueue`/`DeferredUnmapOwners` que `DeviceMemoryManager` (`Unmap`/`Free`/`UnregisterProcess`) e `Tegra::MemoryManager::Unmap` usam, com modelos da SMMU e do VA da GPU; 10.32: `RefuseOverlap` recusa, na janela, mapa ou reserva sobre pedido retido (`refused_remaps`); 10.35: `RequestReleases` e `RefuseOverlap(..., &released)` recusam inteiro o lote (`Remap`, `NativeRemap`) que mapeia sobre faixa liberada por entrada anterior; 10.38: `EnterMapRequest`/`MapRequestGuard` e `block_map_requests` (a barreira em dois passos de `BeginUnmapDeferral`, usada na entrada dos 5 pedidos de mapa de `nvhost_as_gpu`); puro (`frame-stats-harness`) |
| `src/video_core/sync_requests.h`, `src/tests/video_core/sync_requests.cpp`, `tools/frame-stats-harness/sync-requests-mutants.py` | `draw-path-plan.md` 32.210: a fila das operações de sincronia do `GPU::Impl` (pedido, serviço por um de cada vez, espera com aviso aos 2 s) e o fim no desligamento (depois do `Stop`, a operação cai sem rodar e quem espera segue; contado); puro (`frame-stats-harness`) |
| `src/video_core/buffer_cache/read_traps.h`, `src/tests/video_core/read_traps.cpp` | `draw-path-plan.md` 32.182: armadilhas de leitura do cache de buffers (rastreador, resposta da leitura) no `native_read_back=trap` (puro; `policy-harness`) |
| `src/video_core/gpu_thread_placement.h`, `src/video_core/gpu_thread_placement.cpp`, `src/tests/video_core/gpu_thread_placement.cpp` | 34 |
| `src/video_core/quiet_pages.h` | 20.1 (ID, política `quiet_invalidations`): 1 bit por página de 4 KiB "invalidar não faz nada" e a época de armar; leitor, setor e pontos que armam |
| `src/video_core/page_ledger.h`, `src/tests/video_core/page_ledger.cpp`, `tools/frame-stats-harness/page-ledger-mutants.py` | `critical-path-study.md` 10.140 (U1 a U3): o livro de páginas (`PageLedger`, `session_page_ledger`), dono único dos mapas quietos, do espelho de escrita segurada, de "a GPU já escreveu" e do alcance, das marcas da render, da posição pendente (`PendingPositions`, máximo em série de `render_pages.h` `RaiseSerial`) e da imagem viva (`LiveImagePages`; a decisão pura `LiveImage::ForEachUncoveredRun` e `Retire`); a posição de retirada (`RetirePosition`, da fonte que o rasterizador entrega em `SetRetireSource`, 10.151); as chamadas do cache de texturas (`LiveImage::Arrive` e `Leave`, sobre `TextureCache::LiveImageTable` em `texture_cache_base.h`); começado pelo `Reset` do `SessionLifecycle`; os acessores de sessão devolvem as partes dele; puro (`frame-stats-harness`) |
| `src/video_core/lot_census.h` | `critical-path-study.md` 10.152 (SB1): o censo `EDEN_LOT_CENSUS=1` dos lotes de download (adições, subtrações e cometimentos por thread e situação; submissões da render por sítio, `SubmitScope`; chamadores de `ClearDownload`); experimento de `AGENTS.md` 4.1, sai depois da leitura; a linha sai em `vk_rasterizer.cpp` `LotCensusReport` |
| `src/video_core/draw_shortcuts.h` | 18.2: decisões puras dos cortes do draw (chave, bind de índice, push de reescala), contadores e as linhas `Draw shortcuts` e `Quiet invalidations` |
| `src/video_core/ring_shortcuts.h` | 23 (RR1, `ring_shortcuts`): decisões puras do atalho de macro, do memo de tradução e do salto do acumulador de uniformes; a linha `Ring shortcuts` |
| `src/video_core/download_staging.h` | The wait may be empty only when the caller already owns a completed fence (async pop). |
| `src/video_core/draw_path_stats.h` | V10.3 (docs/speed-round.md), só estatística: coerência do draw, DP0, uniform rápido, spans por tabela, lotes do `FlushCaching`, escritas de macro, anel e custo por motor e método, com as linhas de log; puro |
| `src/video_core/draw_sides.h`, `src/tests/video_core/draw_sides.cpp` | PD-0 (24), estatística: lado, sondas por sítio, veredito, linha `Draw sides`; puro |
| `src/video_core/buffer_commands.h`, `src/tests/video_core/buffer_commands.cpp`, `src/video_core/render_thread.h`, `src/tests/video_core/render_thread.cpp`, `src/video_core/render_view.h`, `src/video_core/render_pages.h`, `src/tests/video_core/render_view.cpp`, `tools/frame-stats-harness/render-thread-mutants.py`, `tools/frame-stats-harness/render-thread-mutants.sh`, `tools/frame-stats-harness/render-view-mutants.py`, `tools/frame-stats-harness/render-pages-mutants.py` | PD-2 E1-E4; `draw-path-plan.md` 32.84 (identidade da memória e halt de carry), 32.86 (leitura de report pela macro), 32.88 (Mesh postado, WFI e retenção de alvos) |
| `src/video_core/buffer_cache/geometry_binding_memo.h`, `src/tests/video_core/geometry_binding_memo.cpp`, `tools/frame-stats-harness/geometry-binding-memo-mutants.py` | BC-G1 (`draw-path-plan.md` 32.30): memos exatos de binding e sync de vértice/índice, sempre ligados desde E1-B (a política `geometry_bind_memo` saiu); puro (o `dirty_gen` fica em `word_manager.h`) |
| `src/video_core/draw_split.h`, `src/tests/video_core/draw_split.cpp` | PD-1a (24.3): faixas por lado, overlay das flags sujas; PD-1b: `LateSets`; puro |
| `src/video_core/draw_end_outcomes.h` | D4 (docs/ocarina-walk-design.md 30 and 31), statistics only: where each draw.end of the 3D engine goes. |
| `src/video_core/fence_shutdown.h` | The stop predicate and the transition to waiting use the same mutex. |
| `src/video_core/contiguous_run_cache.h` | V8.3 (docs/speed-round.md): o memo de `MemoryManager::DeviceContiguousSize`, um trecho invalidado só por mudança da tabela que o toque, com marca de mudança em curso e época; puro |
| `src/video_core/front_wake.h` | SL-1 (critical-path-study.md 8.6), policy front_wake=event: the front's wake event and the table of words suspended channels wait for (the latch a landed write lights). |
| `src/video_core/forced_wait_slice.h` | NAF-M (draw-path-plan.md 32.131), statistics only: the split of a forced fence wait (emission, fences ahead, tail, wake) and the buckets it shares; the name is that of the removed SP-T-M. |
| `src/video_core/fence_wait_stats.h` | D5 (docs/ocarina-walk-design.md 30 and 31), statistics only: what the forced fence wait of an unmet native |
| `src/video_core/frame_stats.h` | Completion cadence of RendererVulkan::Composite on the CPU (docs/frame-stats-design.md). |
| `src/video_core/frame_stats_session.cpp` | Numbers `sessao N` in the log and in the file name. The only process-wide state of the feature, |
| `src/video_core/frame_stats_session.h` | Glue of the completion-cadence statistics (docs/frame-stats-design.md): the real clock, the |
| `src/video_core/gpu_written_list.h` | `SplitByPage` e `Compose` (15.13 passo 5(c)); puro |
| `src/video_core/gpu_written_list_indirect.h` | SL-5 (`gpu_written_lists=indirect`): `Classify` (tipos de entrada), motivos de queda e de leitura de volta, marcadores (`Placeholder`, `GridSlot`), `SlotTable`, a decisão do draw carregado na trás (`DrawSlot`, `CheckDraw`, `DrawReadBack`); puro |
| `src/video_core/gpu_written_list_indirect_front.h` | SL-5: `RunTagged` (execução marcada do nosso interpretador Turing), `Places`, `ComputeFront` (porte próprio do xLichx `nx2_list_indirect.h`), `DrawPlaces` e `DrawFront` (tipo draw, porte próprio do mecanismo do xFritchx `nx2_list_draw.h`); puro |
| `src/video_core/gpu_wait_origins.h` | GW: esperas de GPU fora da trás por origem; puro |
| `src/video_core/guest_callback_stats.h` | 19.1: chamadas do JIT por núcleo do jogo e sua linha; puro |
| `src/video_core/unified_memory_eligibility.h` | UM-1 (docs/unified-memory-plan.md 4.2), só estatística: elegibilidade dos bindings à memória do jogo, tabela de páginas escritas e linha; puro |
| `src/video_core/gpu_written_pages.h` | `GpuWrittenPages` (bit pegajoso por página escrita pela GPU), `RangeMemo` (15.13 passo 2); `SessionCleanMemoGpuEpoch` (10.65.1); puro |
| `src/video_core/held_write_answer.h` | `PlanHeldWrite`, `HeldMirrorAnswer` (draw-path-plan.md 11); puro |
| `src/video_core/gpu_timestamp.h` | The GPU timestamp of query reports (docs/ocarina-walk-design.md 9.1, P-1). Own port of |
| `src/video_core/health.h` | R5 (docs/architecture-plan.md 12.6.6): the health signs of a session (`VIDEO_HEALTH_SIGNS`: storage, textures, rejections; `NoteHealth`, only inside failing branches), the translation degradations summed per session (`NoteProgramHealth`, a ledger that counts a program hash once), `BeginHealthSession`, `TakeHealthSnapshot` and `FormatHealth`, the text of the `[Health]` block; pure |
| `src/video_core/health.cpp` | R5: `ReportHealth`, the `[Health]` block logged once per session (called by `System::ShutdownMainProcess`) |
| `src/video_core/host_shader_caps.h` | R3 (`docs/architecture-plan.md` 12.6): the Vulkan device to `Shader::Profile` and `Shader::HostTranslateInfo` mapping, pure: `DeviceCaps` (one per `Device` getter), `HostPolicies`, `ProfileFromCaps`, `HostFromCaps`, `ComputeProfileFromCaps`, with the driver rules; the `PipelineCache` fills `DeviceCaps` from the getters, the dumps' hidden case from a facts file (`[.host-facts]`) |
| `src/video_core/macro_read_sim.h` | MD-0: `Tracker` e a simulação estatística; puro |
| `src/video_core/macro_read_md.h` | MD: `Mechanism`, `AnswerRead`, notas; puro |
| `src/video_core/macro_read_md_memory.h` | MD: geração e página do gerenciador |
| `src/video_core/macro_effects.h` | o que uma macro escreve em qualquer caminho; puro |
| `src/video_core/macro_on_back.h` | `macro_on_back`: dono por posição; puro |
| `src/video_core/compute_entry_class.h`, `src/tests/video_core/compute_entry_class.cpp` | MD: efeito por método de compute |
| `src/video_core/map_generation.h` | The mapping generation of one GPU address space (docs/gpu-contract-inventory.md 7.9.37, P1): a change scope that bumps on entry and on exit, and the reader protocol of every result kept from the page table |
| `src/video_core/mesh_draw.h` | Task and mesh pipelines and draws (B4 step 7, docs/native-shader-gaps.md S15.44 and S15.48; S15-D15 in S15.37): |
| `src/video_core/mesh_state.h` | The state a Switch 2 task or mesh program is translated with (B4, docs/native-shader-gaps.md S15.37 S15-B4, S15-D16 |
| `src/video_core/mesh_stats.h` | The [Mesh] line (B4 step 8, docs/native-shader-gaps.md S15.44 and S15.48): task and mesh pipelines and draws per |
| `src/video_core/register_write_stats.h` | D3 (docs/ocarina-walk-design.md 9.3), statistics only: the 3D engine's register writes that repeat |
| `src/video_core/shader_build_stats.h` | V4.3 (docs/speed-round.md), só estatística: carga do cache de pipelines, construções por etapa, esperas do Vulkan worker e as linhas `[Shaders] load:`, `[Shaders] slow:` e `Shader builds:`; puro |
| `src/video_core/pipeline_cache_compaction.h` | V7.2 item 3 (docs/speed-round.md): de que registros do arquivo do cache de pipelines (`vulkan.bin`) a carga o reescreve sem (falhou, velho pelo salt, chave repetida) e quando não reescreve, dizendo por quê; puro. Consumidores: `PipelineCache::LoadDiskResources` com `VideoCommon::LoadPipelines` e `VideoCommon::RewritePipelineFile` |
| `src/video_core/shader_dump_env.h` | S15-D33: o ambiente de um programa dumpado (`<id>_<hash>_<estágio>.env`: endereço inicial, deslocamento, memórias, workgroup, leituras de cbuf), escrito pelo `DumpImpl` e lido pelo caso `[.native-shader-captured]`; puro |
| `src/video_core/staging_invalidate.h` | Immutable CPU-visibility descriptor of a download staging allocation (inventory 7.7.4/7.7.5). |
| `src/video_core/work_outcomes.h` | These are observations of existing exits, not instructions to execute or retry work. |

### `src/video_core/engines/`

| Arquivo | O que é |
| --- | --- |
| `src/video_core/engines/front_instance_loop.h` | C-2 (ocarina-walk-design.md 38, 41.1): laço de instância na frente; não manda `draw.end` no laço nem `vertex_buffer.first/count` repetido; porte do Fritchii `bd27dc7` |
| `src/video_core/engines/front_method_class.h` | CQ5: a classe de cada método 3D numa tabela `constexpr`, lida por `FrontWrite` e `DrawManager::IsInstanceLoopMethod` |
| `src/video_core/engines/macro_back_writable.h` | métodos 3D que uma macro na trás pode escrever |
| `src/video_core/engines/list_indirect_engine.h` | SL-5: o que as frentes de compute e 3D fazem com os slots do renderizador (soltar, ler de volta com dreno, contar a leitura) |
| `src/video_core/engines/front_sim_note.h` | MD: `NoteSent` classifica cada método 3D |
| `src/video_core/engines/native_acquire_fences.h` | V1, V9: política `native_acquire_fences`; puro |
| `src/video_core/engines/acquire_answer.h`, `src/tests/video_core/acquire_answer.cpp`, `tools/frame-stats-harness/acquire-answer-mutants.py` | C-3 relaxado: `acquire_answer`; puro |
| `src/video_core/engines/front_release_notes.h`, `src/tests/video_core/front_release_notes.cpp` | SL-4: `front_release_notes`; notas de report 3D e cópia, contadores; puro |
| `src/video_core/front_qmd.h`, `src/tests/video_core/front_qmd.cpp` | SL-4: escalonador de QMD da frente numa tabela própria (tentativa, espera, perda, retomada); puro |
| `src/video_core/qmd_read.h`, `src/tests/video_core/qmd_read.cpp`, `tools/frame-stats-harness/qmd-read-mutants.py` | QR-1 (experimento): política `qmd_read` (`flush`, `inline`, `direct`, `verify`); fonte da leitura do QMD por modo e escopo, comparação, contadores e linha `QMD reads`; puro |
| `src/video_core/inline_upload_runs.h`, `src/tests/video_core/inline_upload_runs.cpp`, `tools/frame-stats-harness/inline-upload-runs-mutants.py` | 32.199 (experimento): política `inline_upload_runs` (`word`, `run`); se a entrada seguinte do anel continua a escrita de macro na porta do upload, se a palavra pode ficar retida (página de 4 KiB, fim do upload), contadores e linha `Inline upload runs`; puro |
| `src/video_core/ring_publish.h`, `src/tests/video_core/ring_publish.cpp`, `tools/frame-stats-harness/ring-publish-mutants.py` | `front_publish`; puro |
| `src/video_core/vulkan_common/oom_fallback.h`, `src/tests/video_core/oom_fallback.cpp`, `tools/frame-stats-harness/oom-fallback-mutants.py` | Lote A (`architecture-plan.md` 14): cooldown do alívio do staging (A3) e escolha do sampler emprestado (A4); puro |
| `src/video_core/texture_cache/pending_framebuffer_removals.h`, `src/tests/video_core/pending_framebuffer_removals.cpp`, `tools/frame-stats-harness/pending-fb-mutants.py` | PD2-E5-T1 (`draw-path-plan.md` 32.13): remoção adiada de framebuffers por `UnmapMemory` (`FramebufferRemoval`, `PendingRemovalPlan`); puro |
| `src/core/timing_thread_stop.h`, `src/tests/core/timing_thread_stop.cpp`, `tools/frame-stats-harness/timing-thread-stop-mutants.py` | `draw-path-plan.md` 32.213: a parada da thread `HostTiming` no `CoreTiming::Reset` (pede a parada antes de acordar os eventos; a ordem inversa deixava a thread parada e o `join` sem volta); puro (`frame-stats-harness`) |
| `src/core/service_stop.h`, `src/tests/core/service_stop.cpp`, `tools/frame-stats-harness/service-stop-mutants.py` | `critical-path-study.md` 10.14: parada que roda uma vez só (`StopOnce`: `ServerManager::Stop`, `Conductor::Stop`, segunda chamada espera a primeira) e admissão de servidores de serviço (`ServiceAdmission`: recusa e conta depois de `StopServiceThreads`); 10.16: fim permanente do `terminate_event` do áudio (`TerminateLatch`) e parada única do `SystemManager` (`StopRegistry`); puro (`frame-stats-harness`) |
| `src/common/commit_wait.h`, `src/tests/common/commit_wait.cpp`, `tools/frame-stats-harness/commit-wait-mutants.py` | Lote A (`architecture-plan.md` 14, A6): espera curta no limite de commit do Windows (`CommitWaitLoop`, `NewHandlerWindow`); puro; a fiação Win32 está em `src/common/memory_detect.cpp` |

### `src/video_core/host_shaders/`

| Arquivo | O que é |
| --- | --- |
| `src/video_core/host_shaders/convert_abgr8_to_x8d24.frag` | A8B8G8R8_UNORM -> X8_D24_UNORM (bytes 0 to 2 as the 24 depth bits), ported from Frizti/Fritchii 4f5c531 |
| `src/video_core/host_shaders/convert_x8d24_to_abgr8.frag` | X8_D24_UNORM -> A8B8G8R8_UNORM, the inverse, ported from Frizti/Fritchii 4f5c531 |
| `src/video_core/host_shaders/queries_segment_sum.comp` | version 450 |
| `src/video_core/host_shaders/vulkan_occl_flag.frag` | Early-fragment-tests BDA occlusion flag writer (`EDEN_OCCL_FLAG`) |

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
| `src/video_core/query_cache/streamer_owner.h`, `src/tests/video_core/streamer_owner.cpp` | `critical-path-study.md` 10.178 FN2-B1: owner of each query streamer (back or render thread) with its evidence; the masks the posted fence (`posted_fence=post`) commits and requires quiet |

### `src/video_core/renderer_vulkan/`

| Arquivo | O que é |
| --- | --- |
| `src/video_core/renderer_vulkan/compute_write_order.h` | S16.44: as barreiras da ordem das escritas de compute (antes do dispatch, antes do render pass seguinte, no `WaitForIdle`) sempre ligadas (a política `compute_write_order` saiu em E1-B), e o bit "escrita de compute pendente" do scheduler (`Tracker`); só inteiros, conferidos por `static_assert` em `vk_rasterizer.cpp` e `vk_scheduler.cpp`; porte próprio do Fritchii `57ed438cdc` |
| `src/video_core/renderer_vulkan/vk_list_slots.h`, `src/video_core/renderer_vulkan/vk_list_slots.cpp` | SL-5: `ListSlotBuffer`, os slots das palavras carregadas no host (cópia no lugar da entrada, forma de dispatch indireto, leitura de volta); porte próprio do xLichx `Nx2ListSlots`, sem palavras devidas |
| `src/video_core/renderer_vulkan/pipeline_cache_owner.h` | V3.1 item 4 (docs/speed-round.md): quem guarda o cache dos pipelines no Vulkan, pela política `vk_pipeline_cache=auto/app` (`auto`: o driver nos proprietários NVIDIA e AMD), e a linha de log do valor efetivo; ids conferidos por `static_assert` em `vk_pipeline_cache.cpp`; porte próprio do Fritchii `70b39fe1` |
| `src/video_core/renderer_vulkan/pipeline_key_registers.h` | 18.2 item 1: registradores que `FixedPipelineState::Refresh` lê (terceira tabela suja, flag `Dirty::PipelineKey`) e as entradas que não são registrador |
| `src/video_core/renderer_vulkan/query_value_copy.h` | The dependency between two copies of query values (inventory 7.5.40 part 2, 7.5-B9): a transfer write that |
| `src/video_core/renderer_vulkan/vk_side_queue.h`, `src/video_core/renderer_vulkan/vk_side_queue.cpp` | `Vulkan::SideQueue`: fila auxiliar Vulkan dedicada para cópias de read-back assíncronas (`EDEN_READ_SIDE_COPY`) sincronizadas por timeline semaphore fora da fila principal |

### `src/video_core/texture_cache/`

| Arquivo | O que é |
| --- | --- |
| `src/video_core/texture_cache/cbuf_array_read.h` | Bounded reads of a cbuf texture array: whole words inside the bound size, 0 past it (S18.9). |
| `src/video_core/texture_cache/alias_cover.h` | D1 (docs/ocarina-walk-design.md 9.2): whether one alias copy of a joined image writes the whole new image; P-2a (same doc, 39 and 41.2) decides the join's upload with it (`DecideUpload`). |
| `src/video_core/texture_cache/bc_transcode.h` | Pure layout of the GPU ASTC -> BC1/BC3 transcode (inventory 7.11.12, item 4): where each level's |
| `src/video_core/texture_cache/buffer_texture_record.h` | What the draw does with the one record of a buffer-backed texture table that a one-element descriptor names |
| `src/video_core/texture_cache/buffer_texture_view.h` | The aspect an image view was created with, as the backend reports it (Vulkan: ImageView::ViewAspectMask). |
| `src/video_core/texture_cache/clear_cover.h` | "The clear covers the image" (docs/gpu-contract-inventory.md 7.10.8 and 7.10.11, step 1). |
| `src/video_core/texture_cache/confirmed_gpu_images.h` | Lock-free seqlock table of clean GPU-modified images & pending target exclusions (`posted_blit=proven`, 10.256). |
| `src/video_core/texture_cache/depth_color_conversion.h` | Which shader converter a copy between a depth and a colour image of the same bytes takes (CopyImage, ConvertImage); X8_D24 <-> A8B8G8R8 ported from Frizti/Fritchii 4f5c531. |
| `src/video_core/texture_cache/discard_watch.h` | The alarms of the discard of contained images (docs/gpu-contract-inventory.md 7.10.18, step 2; a declared |
| `src/video_core/texture_cache/discarded_ranges.h` | The record of the images discarded without a download (docs/gpu-contract-inventory.md 7.10.16 and 7.10.18, step 2). |
| `src/video_core/texture_cache/framebuffer_view_index.h` | Índice reverso lock-free de `ImageViewId` -> `FramebufferId`s para poda em `DeleteImageView` e reciclagem de slots em `TextureCache`. |
| `src/video_core/texture_cache/handle_table_cache.h` | Four-way LRU cache of decoded buffer-backed texture handle tables with MRU-first memcmp and in-place descriptor preservation (TC-M1, draw-path-plan.md 32.96, 32.100). |
| `src/video_core/texture_cache/resolve_stats.h` | What the view resolution of a graphics draw (TextureCache::FillImageViews, the `resolve` span) spends its time on: |
| `src/video_core/texture_cache/superseded_target.h`, `src/video_core/texture_cache/collector_budget.h` | 7.10.37: the superseded target sweep decision; the collector pass budget. |
| `src/video_core/texture_cache/video_memory_census.h` | 7.10.38, VM-0: class and age of a live image for the `Video memory by class` line (statistics only). |
| `src/video_core/texture_cache/upload_staging.h` | Inventory 7.11-B4 (docs/gpu-contract-inventory.md 7.11.14, 7.11.15): the input staging buffer of |
| `src/video_core/texture_cache/view_descriptor_index.h` | V2.1 (docs/speed-round.md): o índice reverso view → (canal, descritor) dos mapas `image_views` de cada canal, que `TextureCache::RemoveImageViewReferences` usa no lugar da varredura (porte de Frizti/Fritchii 3871de9d); puro |
| `src/video_core/texture_cache/view_null_reason.h` | R5 (docs/architecture-plan.md 12.6.6, S16.16 M-6): `InvalidTextureEntryReason`, why a texture entry got the null view (address zero, past 40 bits, not mapped), classified only after `IsValidEntry` said no; pure |

### `src/yuzu/game/`

| Arquivo | O que é |
| --- | --- |
| `src/yuzu/game/game_list_projection.cpp`, `src/yuzu/game/game_list_projection.h` | Projeção plana da biblioteca Qt. |
| `src/yuzu/game/metadata_dialog.cpp`, `src/yuzu/game/metadata_dialog.h` | Diálogo "Edit Metadata…" do menu de contexto: título, descrição, ícone e capa, por cópia ou por ID. |
| `src/yuzu/game/game_row.cpp`, `src/yuzu/game/game_row.h`, `src/yuzu/game/row_fields.h` | Vista `list` plana e delegate de linhas com `rowFields`/`cardRows`; `CardStyle` e texto dos campos, também nos cartões. |
| `src/hid_core/frontend/return_to_frontend_filter.h` | Synchronous per-device filter before NPad reads EmulatedController buttons (3d-B1). |
| `src/yuzu/theme/frontend_return.h` | Pure state machine for returning to the frontend menu during gameplay (3d-B2). |
| `src/yuzu/theme/search_keyboard.cpp`, `src/yuzu/theme/search_keyboard.h` | Lightweight modal on-screen keyboard bound to the library search field (3d-B3). |
| `src/yuzu/theme/commands.cpp`, `src/yuzu/theme/commands.h`, `src/yuzu/theme/command_ids.h` | Registro fechado dos IDs de comando do formato para `QAction` (ligada uma vez; sem operação vira espaço desabilitado); `panel-toggle:<id>` vira ação própria que emite `PanelToggleRequested`; a tabela de IDs sem Qt é a do leitor. |
| `src/yuzu/theme/look.cpp`, `src/yuzu/theme/look.h` | `look` (8.6): `LookFonts` (arquivos de fonte dos looks, um registro por composição, soltos na troca), fonte, cor, imagem e nove-fatias de um look, e a folha dos botões de um `actions`. |
| `src/yuzu/theme/status_bar_gate.cpp`, `src/yuzu/theme/status_bar_gate.h` | `StatusBarGate` (8.6): a barra de status da janela sob `nativeStatusBar: false` (escondida, "Show Status Bar" desmarcado e desabilitado; a escolha do jogador guardada e devolvida). |
| `src/yuzu/theme/setting_registry.cpp`, `src/yuzu/theme/setting_registry.h`, `src/yuzu/theme/setting_ids.h` | Registro de ajustes do tema (8.20): IDs públicos sem Qt (os do leitor) e, no Qt, as entradas com ler, escrever e escopo que a janela entrega; `Write` é só gesto do jogador (linha de log "theme", ou uma por gesto com `Trail::AtGestureEnd` e `EndGesture`), `NotifyChanged` ressincroniza sem escrever; `SetOptions` troca opções e disponibilidade (8.22). |
| `src/yuzu/theme/panel.cpp`, `src/yuzu/theme/panel.h`, `src/yuzu/theme/panel_state.cpp`, `src/yuzu/theme/panel_state.h` | Nó `panel` (8.4): `PanelWidget` (barra de título, "_" e "×", moldura nove-fatias, aberto/recolhido/fechado sem brigar com `visibleWhen`) e, sem Qt, a máquina de estado e o ajuste `theme_panel_states`. |
| `src/yuzu/theme/host.cpp`, `src/yuzu/theme/host.h` | `BuildHost`: árvore oculta de uma camada, com espaços para a lista, a coleção, a busca, o jogo e o overlay; `ShownWhen`/`ApplyRunVisibility` (`visibleWhen`). |
| `src/yuzu/theme/sheet.cpp`, `src/yuzu/theme/sheet.h` | `style.sheet` sem Qt: `url(...)` e `@token@` fora de comentários, `@import` recusado, `ExpandSheet` (o validador e o aplicador leem as mesmas referências) e `SheetColor` (`#rrggbbaa` vira `rgba()`). |
| `src/yuzu/theme/frame_edges.cpp`, `src/yuzu/theme/frame_edges.h` | `nativeFrame: false`: `FrameEdges` (oito faixas de redimensionar pelo sistema, ocultas maximizada) e `SetFrameless` da janela principal. |
| `src/yuzu/theme/settings_look.h` | `SettingsLook`: o `settings` da interface com as imagens decodificadas, que `ConfigureDialog::ApplyThemeLook` usa para rearranjar a janela de ajustes. |
| `src/yuzu/theme/game_surface.cpp`, `src/yuzu/theme/game_surface.h` | 6b: `PlanGameSurface` (onde fica o jogo por modo, execução, tela cheia e vaga), `GameSurfaceHost` (move o `render_window` e a tela de carga, foco de volta ao acionador) e `PlaceOverlay` (overlay encaixado ou flutuante). |
| `src/yuzu/theme/leaves.cpp`, `src/yuzu/theme/leaves.h`, `src/yuzu/theme/entry_snapshot.h` | Folhas `text`/`image`/`details` que seguem o `EntrySnapshot` publicado pela `GameList`; `minSize` como tamanho preferido; folha `setting` e o menu de `settings-menu:<panel>` (8.20), sincronizados com sinais bloqueados. |
| `src/yuzu/theme/theme_host.cpp`, `src/yuzu/theme/theme_host.h` | Troca atômica das composições em volta do mesmo `GameList`; ícones só pelo mapa validado. |
| `src/yuzu/theme/choice.cpp`, `src/yuzu/theme/choice.h` | Preferência de aparência versionada (`appearance_choice`). |
| `src/yuzu/theme/catalog.cpp`, `src/yuzu/theme/catalog.h` | Catálogo: embutidos, `themes/` do jogador e depois `<pasta do exe>/themes/` (sobreposição pelo ID), e variante pelo modo da lista. |
| `src/yuzu/theme/image.cpp`, `src/yuzu/theme/image.h` | Leitura de imagem de pacote com o decodificador fixado pela extensão. |
| `src/yuzu/theme/media_provider.cpp`, `src/yuzu/theme/media_provider.h` | Provedor assíncrono de mídia por cadeia, com limites de entrada/saída/fila/LRU, efeitos estáticos e contraste `accentFrom`; candidatos de cada nome na ordem das fontes de imagem (`SetImageSourceOrder`). |
| `src/yuzu/theme/themes.qrc`, `src/yuzu/theme/structure.qss` | Recurso Qt dos pacotes embutidos `classic` e dos overlays `overlay-padrao`, `neon`, `flat`, `compacto`, `vidro` (`packages/<id>/theme.json`; `studio`, `lounge`, `emuamp`, `launcher-demo`, `list-details-demo` e `lichii` são dado em `dist/themes/<id>/`, copiados pelo build para `<pasta do exe>/themes/`), validados por `LoadBuiltinPackage`, e a folha estrutural única (cores por `palette()`, tokens de status por `StyleApplier::StructureSheet`). |
| `src/yuzu/theme/appearance_picker.cpp`, `src/yuzu/theme/appearance_picker.h` | Configurar → UI: tema da interface e da biblioteca e um combo por grupo de opções, aplicados e salvos a cada troca pela prévia e confirmação do `ThemeHost`; cópia editável (`CreateEditableCopy`), Abrir pasta e a linha de recuperação. |
| `src/yuzu/util/scroll_page.cpp`, `src/yuzu/util/scroll_page.h` | `ScrollPage` (página de configuração dentro de rolagem sem moldura) e `ClampToScreen` (tamanho dentro da tela, refeito ao mostrar, quando a moldura da janela já existe), usados por Configurar e Propriedades. |
| `src/yuzu/theme/manifest.cpp`, `src/yuzu/theme/manifest.h` | Leitor tipado de manifestos e resolução dos layouts por variante e largura. |
| `src/yuzu/theme/status.cpp`, `src/yuzu/theme/status.h`, `src/yuzu/theme/status_leaf.cpp`, `src/yuzu/theme/status_leaf.h` | Folha `status` (8.4): campos fechados, sem Qt a regra do LED de shaders (`ClassifyShaderState`, `InCacheWindow`), `{n}` e a bateria em barras; `StatusLeaf` pinta o LED e as barras a partir do `StatusSnapshot` que a `MainWindow::PublishThemeStatus` monta na cadência da barra de status. |
| `src/yuzu/theme/host_metrics.cpp`, `src/yuzu/theme/host_metrics.h` | 8.4: memória do processo, livre no sistema e % de CPU do processo, aritmética pura sobre leituras injetadas (`CpuPercent`, `ParseStatmResident`) e o leitor por plataforma (`ReadHost`: Windows `K32GetProcessMemoryInfo`/`GlobalMemoryStatusEx`/`GetProcessTimes`; Linux `/proc/self/statm`/`sysinfo`/`getrusage`). |
| `src/yuzu/theme/overlay.cpp`, `src/yuzu/theme/overlay.h` | Camada `overlay` (8.2) sem Qt: blocos e âncoras fechados, resolução base → variante → opções, linhas do layout (duas colunas), posição pela âncora e os ajustes do jogador por pacote (`overlay_hidden_blocks`, `overlay_positions`). |
| `src/yuzu/render/overlay_view.cpp`, `src/yuzu/render/overlay_view.h` | `OverlayView`: blocos do overlay montados a partir do tema e pintados de um `OverlaySnapshot` imutável (preenchido pelo `PerformanceOverlay`, dono das métricas); gráfico em polilinha; parte estática em cache por tamanho, DPR e layout; `ResolveOverlayColors` também para o `PoliciesOverlay`. |
| `src/yuzu/theme/style.cpp`, `src/yuzu/theme/style.h` | Resolução do estilo (papéis, derivados, luminância, contraste), sem Qt. |
| `src/yuzu/theme/style_apply.cpp`, `src/yuzu/theme/style_apply.h` | Aplica o estilo resolvido: paleta, folha estrutural e QSS gerado, conjunto de ícones, estilo de widgets, fonte, fundo da janela e moldura; "é escuro?" do tema ativo. |
| `src/yuzu/theme/controller_router.cpp`, `src/yuzu/theme/controller_router.h`, `src/yuzu/theme/pad.h` | Botões do controle encaminhados ao widget focado, com repetição e regiões de foco (L e R). |
| `src/yuzu/theme/path_util.h` | Caminhos de recurso construídos e lidos como UTF-8 (nunca `path::string()`). |
| `src/yuzu/theme/status_chips.h` | IDs públicos dos indicadores da barra de status e a propriedade que os marca. |
| `src/yuzu/theme/package.cpp`, `src/yuzu/theme/package.h` | Descoberta de pacotes externos em `themes/`, colisões de ID e validação de recursos locais. |
| `src/yuzu/theme/validate_cli.cpp`, `src/yuzu/theme/validate_cli.h` | `vibeden --validate-theme <pasta>`: `LoadPackage` do catálogo, uma linha `arquivo<TAB>caminho<TAB>mensagem` por problema, saída 0, 1 ou 2; despachado por `main.cpp` antes de qualquer janela. |
| `dist/themes/THEMES.md`, `docs/config/theme-v1.schema.json` | Guia em inglês para colar num agente (vocabulário fechado, recursos, validador, três exemplos) e o schema com `description` e `examples` por campo; copiados ao lado do executável por `src/yuzu/CMakeLists.txt` (pós-build). |
| `src/frontend_common/metadata_scraper/services.h`, `src/frontend_common/metadata_scraper/screenscraper.cpp`, `src/frontend_common/metadata_scraper/thegamesdb.cpp`, `src/frontend_common/metadata_scraper/transport.h` | Clientes do ScreenScraper (API v2: `jeuRecherche.php`, `ssuserInfos.php`, pausa de 1,2 s, códigos de limite) e do TheGamesDB (`ByGameName`, `Images`, nomes por ID, `remaining_monthly_allowance`) sobre a interface `Transport`/`Clock`, que os testes trocam por respostas gravadas. |
| `src/frontend_common/metadata_scraper/scraper.cpp`, `src/frontend_common/metadata_scraper/scraper.h` | `RunScrapeCommand`: argumentos de `vibeden --scrape-metadata`, credenciais pelas variáveis `VIBEDEN_*`, casamento (único, ambíguo, nenhum, `--pick`), ordem por campo (ScreenScraper e depois TheGamesDB), parada por limite, uma linha por jogo e o resumo (códigos de saída em `ExitCode`). |
| `src/frontend_common/metadata_scraper/https_transport.cpp`, `src/frontend_common/metadata_scraper/https_transport.h` | O `Transport` do app: `httplib` com OpenSSL por `common/httplib.h`, só HTTPS, erro sem a URL; e o relógio real. |
| `src/qt_common/game_list/library_metadata.cpp`, `src/qt_common/game_list/library_metadata.h` | Resolução de nomes, caminho de boot e metadados locais (`vibeden-game.json`, por ID e `scraped/`) do catálogo: leitura, caminhos, gravação atômica (`WriteLibraryMetadata`, `WriteLibraryCover`) e ordem das fontes (`ParseMetadataSourceOrder`, `ResolveLibraryTexts`, `MetadataSourceTally`). |
| `src/frontend_common/metadata_scraper/metadata_writer.cpp`, `src/frontend_common/metadata_scraper/metadata_writer.h`, `src/frontend_common/metadata_scraper/image.cpp`, `src/frontend_common/metadata_scraper/image.h`, `src/frontend_common/metadata_scraper/text.cpp`, `src/frontend_common/metadata_scraper/text.h` | Buscador de metadados (8.24), sem Qt: a camada `scraped/` (`BuildMetadataJson` corta a descrição ao teto de 16 KiB do leitor, `WriteFileAtomically`, `WriteScrapedGame`), imagem dentro de 4096 px (`PrepareImage`, JPEG reduzido pelo `stb`), chave de casamento (`NormalizeTitle`), ID em 16 hexadecimais e `Redactor` das credenciais. |

## 3. Ferramentas nossas em `tools/`, por pasta

Comandos e cobertura em `tools/README.md`.

| Ferramenta | O que é | Arquivos |
| --- | --- | --- |
| `qt-library-harness` | Biblioteca Qt e Propriedades. | `tools/qt-library-harness/library.cpp`, `tools/qt-library-harness/properties.cpp`, `tools/qt-library-harness/theme.cpp`, `tools/qt-library-harness/validate_cli.cpp`, `tools/qt-library-harness/overlay.cpp`, `tools/qt-library-harness/status.cpp`, `tools/qt-library-harness/qt_lint.py`, `tools/qt-library-harness/run.sh` |
| `jit-oracle` | Oráculo diferencial do JIT A64 (dynarmic x64): programas ARM64 aleatórios na árvore de trabalho contra uma revisão de referência, com alocador de registradores instrumentado (`jit_oracle.py --help`). | `tools/jit-oracle/jit_oracle.py`, `tools/jit-oracle/probe.cpp`, `tools/jit-oracle/stubs.cpp` |
| `qt-check` | g++ `-fsyntax-only` of the Qt frontend (`src/yuzu`), which `msvc-check` skips (`qt-check/README.md`). | `tools/qt-check/run.sh` |
| `metadata-scraper-harness` | Buscador de metadados (8.24) sobre respostas gravadas: núcleo e comando, sem rede; mutantes por nome. | `tools/metadata-scraper-harness/cases.cpp`, `tools/metadata-scraper-harness/mutants.py`, `tools/metadata-scraper-harness/run.sh` |
| `theme-manifest-harness` | Leitor, resolução de variantes/larguras e descoberta de pacotes de tema sem Qt; schema com `description`/`examples` em todo campo e os três exemplos de `THEMES.md` lidos pelo leitor real. | `tools/theme-manifest-harness/manifest.cpp`, `tools/theme-manifest-harness/run.sh`, `tools/theme-manifest-harness/schema_check.py`, `tools/theme-manifest-harness/path_lint.py` |
| `windows` | build, deploy, rodadas e logs no Windows do usuário (`vibeden.ps1`, perfis rastreados em `vibeden.profiles.psd1`, caminhos no `vibeden.local.psd1`; `tools/windows/README.md`), simbolizador de crash PDB (`symbolize_pdb.py`) e `mods/<ID>/`: mods recomendados por título, como dado (FE: gerador do cheat de taxa fixa do mod `60 FPS`) | `tools/windows/vibeden.local.example.psd1`, `tools/windows/symbolize_pdb.py`, `tools/windows/mods/04007EF01F8AE000/make_rate_cheat.py` |
| `debug-server` | adaptador MCP/JSON-RPC (`debug_mcp.py`), cliente CLI sem aspas JSON (`ctl.py`) e tocador de roteiros (`run_route.py`) para dirigir o emulador ao vivo | `tools/debug-server/debug_mcp.py`, `tools/debug-server/ctl.py`, `tools/debug-server/run_route.py`, `tools/debug-server/test_debug_mcp.py` |
| `nx2-audio-harness` | — | `tools/nx2-audio-harness/fakes/audio_core/audio_core.h`, `tools/nx2-audio-harness/fakes/audio_core/sink/sink.h`, `tools/nx2-audio-harness/fakes/audio_core/sink/sink_stream.h`, `tools/nx2-audio-harness/fakes/common/logging.h`, `tools/nx2-audio-harness/fakes/common/string_util.h`, `tools/nx2-audio-harness/fakes/core/core.h`, `tools/nx2-audio-harness/fakes/core/core_timing.h`, `tools/nx2-audio-harness/fakes/core/hle/kernel/k_event.h`, `tools/nx2-audio-harness/fakes/core/hle/service/audio/errors.h`, `tools/nx2-audio-harness/fakes/core/hle/service/ipc_helpers.h`, `tools/nx2-audio-harness/fakes/core/hle/service/kernel_helpers.h`, `tools/nx2-audio-harness/fakes/core/hle/service/service.h`, `tools/nx2-audio-harness/fakes/core/memory.h`, `tools/nx2-audio-harness/fakes/fmt/ranges.h` |
| `theme-art` | generator of the EmuAmp theme package's PNGs (9-slice frames at 1x and @2x, glyphs, LEDs, `slices.json`) and an optional layout preview; deterministic, Pillow only, no third-party art | `tools/theme-art/emuamp.py` |
| `sparse-vector-harness` | `SparseLargeVector` regions (game-notes.md G1) | `tools/sparse-vector-harness/run.sh` |
| `hwacod-harness` | hwopus 100 (game-notes.md G4) | `tools/hwacod-harness/run.sh`, `tools/hwacod-harness/mutants.py`, `tools/hwacod-harness/stubs.cpp` |
| `diagsession-json` | converts a Visual Studio CPU profile (`.diagsession`) into a compact JSON for diagnosis (`diagsession-json/README.md`); a diagnosis tool, not a harness. | `tools/diagsession-json/diagsession_json.py`, `tools/diagsession-json/test_diagsession_json.py` |
| `etl-ledger` | who waits for whom, from the context switches of a Windows kernel ETL capture (`docs/critical-path-study.md` 8.1); a diagnosis tool, not a harness, with no test. | `tools/etl-ledger/etl_ledger.py` |
| `code-index` | confere que este índice lista todo arquivo nosso de `src/` e `tools/` e nada que sumiu (`--check`); `--skeleton` dá as linhas que faltam | `tools/code-index/code_index.py` |
| `stats-sites` | a guarda de `back-thread-split-plan.md` 3.38: a tabela dos sítios de estatística que rodam em qualquer nível (`BackStats::Enabled()` e os temporizadores de um argumento), com o motivo de cada um; `--check` falha em sítio novo fora dela | `tools/stats-sites/stats_sites.py`, `tools/stats-sites/test_stats_sites.py`, `tools/stats-sites/enabled-sites.tsv` |
| `back-stats-harness` | Stats-B1: o `Report` e o `BeginSession` reais de `back_thread_stats.cpp` com log capturado: duas partidas; níveis (`back-thread-split-plan.md` 3.29): analisador, linhas, alarmes, cabeçalho, um relatório básico lido pelo `perf_report.py`; `Guest callbacks by core` (19.1); o custo por nível (3.38): os portões do cabeçalho, as formas curtas dos alarmes, a linha `Threads:`, as linhas de política; não cobre chamadores nem `core.cpp` | `tools/back-stats-harness/cases.cpp`, `tools/back-stats-harness/mutants.py`, `tools/back-stats-harness/run.sh` |
| `bc-encoder-harness` | shaders reais ASTC→RGBA8→BC1/BC3 na GPU, oráculo BC e layout `bc_transcode.h`; não cobre reserva, pool, cópia nem scheduler | `tools/bc-encoder-harness/gpu.cpp` |
| `cq-harness` | itens do caminho quente de `docs/perf-ledger.md` 9.2: CQ4 (`page_filtered_range_set.h`), CQ5 (`front_method_class.h`; `fmt.sh`: fmt 12), C-2 (`front_instance_loop.h`), V2.1 (`descriptor_table.h`, `view_descriptor_index.h`), MD-0 (`front_sim_note.h`) e DC3-F1 (`image_info.h`, a leitura da entrada TIC), os reais contra o que substituíram; máscara de execução de 23 (RR1); não cobre a fiação | `tools/cq-harness/fmt.sh`, `tools/cq-harness/mutants.py`, `tools/cq-harness/run.sh` |
| `clear-cover-harness` | cabeçalhos puros de 7.10: `texture_cache/clear_cover.h` (clear cobre a imagem; faixa contida) e `texture_cache/discarded_ranges.h` (intervalos dos descartes, cobertura, cópia publicada | `tools/clear-cover-harness/mutants.py`, `tools/clear-cover-harness/mutants.sh`, `tools/clear-cover-harness/run.sh` |
| `command-list-harness` | diagnóstico `EDEN_LIST_DIAG=cmd` (A3/A4), corte e dreno (`draw-path-plan.md` 32.84, 32.97) | `tools/command-list-harness/fakes/common/settings.h`, `tools/command-list-harness/fakes/core/core.h`, `tools/command-list-harness/fakes/video_core/video_core.h`, `tools/command-list-harness/fakes/video_core/control/channel_state.h`, `tools/command-list-harness/fakes/video_core/engines/kepler_compute.h`, `tools/command-list-harness/fakes/video_core/engines/maxwell_3d.h`, `tools/command-list-harness/fakes/video_core/gpu.h`, `tools/command-list-harness/fakes/video_core/guest_memory.h`, `tools/command-list-harness/fakes/video_core/memory_manager.h`, `tools/command-list-harness/fakes/video_core/rasterizer_interface.h`, `tools/command-list-harness/integration.cpp`, `tools/command-list-harness/memory_read_view.cpp`, `tools/command-list-harness/mutants.py`, `tools/command-list-harness/run.sh`, `tools/command-list-harness/extract.py` |
| `common` | shared pieces of the harnesses (the mutation executor). | `tools/common/catch2_executor.py`, `tools/common/catch2_executor_controls.cpp`, `tools/common/header_mutants.py` |
| `dumps` | the single archive of dumped guest shaders, `docs/dumps/shaders.zip` (add an arrival, drop programs that are done with, extract all or one arrival, check against the manifest); its tests are `python3 -I tools/dumps/test_ | `tools/dumps/pipeline_cache.py`, `tools/dumps/shader_zip.py`, `tools/dumps/test_pipeline_cache.py`, `tools/dumps/test_shader_zip.py` |
| `frame-stats-harness` | mutações dos cabeçalhos puros (`macro_read_md.h`, ...) | `tools/frame-stats-harness/compaction-mutants.py`, `tools/frame-stats-harness/compaction-mutants.sh`, `tools/frame-stats-harness/composite-owner-mutants.py`, `tools/frame-stats-harness/buffer-commands-mutants.py`, `tools/frame-stats-harness/buffer-commands-mutants.sh`, `tools/frame-stats-harness/composite-owner-mutants.sh`, `tools/frame-stats-harness/contiguous-run-mutants.py`, `tools/frame-stats-harness/contiguous-run-mutants.sh`, `tools/frame-stats-harness/draw-path-mutants.py`, `tools/frame-stats-harness/draw-path-mutants.sh`, `tools/frame-stats-harness/draw-shortcuts-mutants.py`, `tools/frame-stats-harness/draw-shortcuts-mutants.sh`, `tools/frame-stats-harness/draw-sides-mutants.py`, `tools/frame-stats-harness/draw-sides-mutants.sh`, `tools/frame-stats-harness/draw-split-mutants.py`, `tools/frame-stats-harness/draw-split-mutants.sh`, `tools/frame-stats-harness/quiet-pages-mutants.py`, `tools/frame-stats-harness/quiet-pages-mutants.sh`, `tools/frame-stats-harness/gpu-wait-mutants.py`, `tools/frame-stats-harness/gpu-wait-mutants.sh`, `tools/frame-stats-harness/macro-read-md-mutants.py`, `tools/frame-stats-harness/macro-read-md-mutants.sh`, `tools/frame-stats-harness/macro-read-mutants.py`, `tools/frame-stats-harness/macro-read-mutants.sh`, `tools/frame-stats-harness/run.sh`, `tools/frame-stats-harness/ring-shortcuts-mutants.py`, `tools/frame-stats-harness/ring-shortcuts-mutants.sh`, `tools/frame-stats-harness/setting-mutants.py`, `tools/frame-stats-harness/setting.sh`, `tools/frame-stats-harness/staging-invalidate-mutants.py`, `tools/frame-stats-harness/staging-invalidate-mutants.sh`, `tools/frame-stats-harness/unified-memory-mutants.py`, `tools/frame-stats-harness/unified-memory-mutants.sh`, `tools/frame-stats-harness/work-mutants.py`, `tools/frame-stats-harness/work-mutants.sh` |
| `gpu-timestamp-harness` | P-1: `video_core/gpu_timestamp.h` real (fórmula do timestamp de report e regra de sessão); não cobre a fiação no `GPU::Impl` nem a política (essa é do `policy-harness`) | `tools/gpu-timestamp-harness/run.sh` |
| `gpu-written-lists-harness` | os três cabeçalhos puros da etapa 1 (`gpu-produced-data-plan.md` 15.13); os ganchos de escrita da CPU do `buffer_cache.h` e a ordem da leitura positiva do `vk_rasterizer.cpp`, extraídos (15.36, 15.44); sem o resto da fiação | `tools/gpu-written-lists-harness/mutants.py`, `tools/gpu-written-lists-harness/run.sh`, `tools/gpu-written-lists-harness/cache_hooks.cpp`, `tools/gpu-written-lists-harness/extract_hooks.py`, `tools/gpu-written-lists-harness/hooks_mutants.py` |
| `host-profile` | os fatos crus de um perfil do `vulkaninfo` (`facts`), num arquivo plano que o caso oculto dos dumps lê por `EDEN_NATIVE_HOST_FACTS`; `update` regrava e `check` confere os `docs/reference/host-*/host-facts.txt` (S16.33) | `tools/host-profile/host_profile.py`, `tools/host-profile/test_host_profile.py` |
| `renderdoc` | captura e inspeção (`docs/Debug.md`) | `tools/renderdoc/rdc.py`, `tools/renderdoc/rdc_replay.py`, `tools/renderdoc/test_rdc.py` |
| `logs-index` | generates `docs/logs/INDEX.md` (one row per kept run) and checks the rules of `docs/logs/README.md` (`python3 -I tools/logs-index/logs_index.py --check`; the script's docstring says what fails and what only warns). | `tools/logs-index/logs_index.py`, `tools/logs-index/test_logs_index.py` (`python3 -I` runs it) |
| `logs-prune` | retention of the saved logs (rule in the docstring): `folder` deletes in a local folder, `branch` writes a commit on top of one of the logs branch, no ref moved; called by `vibeden.ps1 logs -Push`/`-Pack`. | `tools/logs-prune/logs_prune.py`, `tools/logs-prune/test_logs_prune.py` (`python3 -I` runs it) |
| `docs-check` | size and line budgets, every doc in `docs/README.md`, every label cited by `src/` and `tools/` found (`--check`); `archive` moves sections to the record; `--commits` checks commit messages | `tools/docs-check/docs_check.py`, `tools/docs-check/test_docs_check.py` |
| `memory-tracker-harness` | `memory_tracker_base.h` e `word_manager.h` reais | `tools/memory-tracker-harness/extract.py`, `tools/memory-tracker-harness/log_stub.cpp`, `tools/memory-tracker-harness/mutants.py`, `tools/memory-tracker-harness/mutants.sh`, `tools/memory-tracker-harness/run.sh`, `tools/memory-tracker-harness/stub/video_core/host1x/gpu_device_memory_manager.h` |
| `mesh-state-harness` | B4 passos 6 a 8: `video_core/mesh_state.h` real (hash, cópia, decisão de releitura do cabeçalho), `video_core/mesh_draw.h` (recusas de pipeline e de draw de task/mesh contra os limites do dispositivo) e `video_core/mesh_ | `tools/mesh-state-harness/mutants.py`, `tools/mesh-state-harness/run.sh` |
| `msvc-check` | approximation of the MSVC build with clang (`msvc-check/README.md`). | `tools/msvc-check/check.py`, `tools/msvc-check/lexical.py`, `tools/msvc-check/run.sh`, `tools/msvc-check/selftest.py` |
| `native-ir-diff` | Investigation tool (native-shader-gaps.md S15.71 test 2, S15.73): the same dumped programs (`.ash` with `.env`) through our translator and a reference fork's, IR normalized and the differences grouped, known form marked | `tools/native-ir-diff/compare.py`, `tools/native-ir-diff/drv.cpp`, `tools/native-ir-diff/log_stub.cpp`, `tools/native-ir-diff/run.sh` |
| `native-lowering-diff` | Per-thread control flow of each native program under both barrier modes (native-shader-gaps.md S15.16, S15.22) | `tools/native-lowering-diff/bitprobe.cpp`, `tools/native-lowering-diff/bitprobe.sh`, `tools/native-lowering-diff/cfg_cmp.cpp`, `tools/native-lowering-diff/corpus.h`, `tools/native-lowering-diff/drv.cpp`, `tools/native-lowering-diff/hash.cpp`, `tools/native-lowering-diff/isa_bits.cpp`, `tools/native-lowering-diff/isa_bits.sh`, `tools/native-lowering-diff/modes.sh`, `tools/native-lowering-diff/pressure_probe.h`, `tools/native-lowering-diff/probe_corpus.h`, `tools/native-lowering-diff/proof.sh`, `tools/native-lowering-diff/proof_tests.sh`, `tools/native-lowering-diff/run.sh`, `tools/native-lowering-diff/scratch_check.cpp`, `tools/native-lowering-diff/shadow_parity.cpp`, `tools/native-lowering-diff/shadow_parity.py`, `tools/native-lowering-diff/shadow_parity.sh`, `tools/native-lowering-diff/shadow_parity_ref.cpp`, `tools/native-lowering-diff/tables.h`, `tools/native-lowering-diff/leak_check.cpp`, `tools/native-lowering-diff/leak_check.sh`, `tools/native-lowering-diff/leak_tests.sh`, `tools/native-lowering-diff/leak_capture.h` |
| `native-mesh-harness` | B4 passo 5: emissão SPIR-V de task e mesh com o backend real (`native_mesh.cpp`): epílogos, terminador, poda P1, P2/P3, `PerPrimitiveEXT` do fragmento; `spirv-val --target-env vulkan1.3`; P6 (`p6_words.cpp`, com `NATIVE_ | `tools/native-mesh-harness/mutants.py`, `tools/native-mesh-harness/p6_words.cpp`, `tools/native-mesh-harness/run.sh` |
| `native-s7-probe` | Builds tools/native-s7-probe/s7_probe.cpp against the frontend objects of tools/native-shader-harness/ir_suite.sh | `tools/native-s7-probe/run.sh`, `tools/native-s7-probe/s7_probe.cpp` |
| `native-shader-harness` | Mutation check of the buffer-backed texture handle forms (docs/native-shader-gaps.md S13.1 and S13.2) | `tools/native-shader-harness/buffer_texture_mutants.py`, `tools/native-shader-harness/buffer_texture_record_mutants.py`, `tools/native-shader-harness/buffer_texture_view_mutants.py`, `tools/native-shader-harness/build_identity.sh`, `tools/native-shader-harness/build_identity_tests.sh`, `tools/native-shader-harness/extract.py`, `tools/native-shader-harness/fingerprint.py`, `tools/native-shader-harness/fingerprint.sh`, `tools/native-shader-harness/handle_table_cache_mutants.py`, `tools/native-shader-harness/index_program_mutants.py`, `tools/native-shader-harness/ir_mutants.py`, `tools/native-shader-harness/ir_mutants.sh`, `tools/native-shader-harness/ir_suite.sh`, `tools/native-shader-harness/log_stub.cpp`, `tools/native-shader-harness/mutants.py`, `tools/native-shader-harness/mutants.sh`, `tools/native-shader-harness/pass_unit.cpp`, `tools/native-shader-harness/run.sh`, `tools/native-shader-harness/storage_caps_mutants.py`, `tools/native-shader-harness/store_extent_mutants.py`, `tools/native-shader-harness/texture_pass_mutants.py`, `tools/native-shader-harness/test_fingerprint.py`, `tools/native-shader-harness/texture_pass_unit.cpp` |
| `native-texture-handle-probe` | The captured BRX tables of a dumped native program (<key>_brx_stage<N>.bin and .txt, shader_environment.cpp), placed | `tools/native-texture-handle-probe/brx_tables.h`, `tools/native-texture-handle-probe/make_translate_copy.py`, `tools/native-texture-handle-probe/probe.cpp`, `tools/native-texture-handle-probe/run.sh`, `tools/native-texture-handle-probe/stubs.cpp` |
| `overlay-figures-harness` | Overlay-B1: `overlay_figures.h` e mutantes; as linhas de thread (`thread_budget`) e os mutantes delas | `tools/overlay-figures-harness/mutants.py`, `tools/overlay-figures-harness/run.sh`, `tools/overlay-figures-harness/thread_budget_unit.cpp`, `tools/overlay-figures-harness/thread_mutants.py` |
| `perf-report` | the figures of a Windows round from its log and frame CSV (`perf-report/README.md`). | `tools/perf-report/perf_report.py`, `tools/perf-report/test_perf_report.py` |
| `policy-harness` | mutações e cenários das políticas L4 | `tools/policy-harness/mutants.py`, `tools/policy-harness/mutants.sh`, `tools/policy-harness/run.sh`, `tools/policy-harness/scenarios.py` |
| `qmd-harness` | casos do escalonador de QMD nativo (G3 do T1) | `tools/qmd-harness/mutants.py`, `tools/qmd-harness/mutants.sh`, `tools/qmd-harness/run.sh` |
| `query-segments-harness` | segmentos de oclusão, publicação de queries e o `fence_manager.h` real | `tools/query-segments-harness/gpu.cpp`, `tools/query-segments-harness/progress.cpp` |
| `register-write-harness` | D3: `video_core/register_write_stats.h` real (tabela dos métodos que repetem o valor do registrador, só estatística); não cobre a contagem em `Maxwell3D::ProcessDirtyRegisters` nem a origem da escrita | `tools/register-write-harness/mutants.py`, `tools/register-write-harness/run.sh` |
| `pipeline-key-harness` | 18.2 item 1: `renderer_vulkan/pipeline_key_registers.h` real contra o `Maxwell3D::Regs` real (fmt 10 baixado uma vez) | `tools/pipeline-key-harness/mutants.py`, `tools/pipeline-key-harness/run.sh` |
| `storage-cache-harness` | binding de storage por ponteiro nativo | `tools/storage-cache-harness/cases.cpp`, `tools/storage-cache-harness/mutants.py`, `tools/storage-cache-harness/run.sh`, `tools/storage-cache-harness/extract.py`, `tools/storage-cache-harness/fakes.h` |
| `upload-reorder-harness` | The mutations of docs/t4-coherence-fix-plan.md 10.5.9, made on COPIES of the real headers in a scratch directory (nothing of the | `tools/upload-reorder-harness/mutants.sh`, `tools/upload-reorder-harness/run.sh` |
| `wall-clock-harness` | 19.1: `common/cpu_features.cpp`, `x64/rdtsc.cpp` e `steady_clock.cpp` reais: `GetGuestCNTPCT` (sem `lfence`) fica entre duas leituras com cerca e na mesma escala; `mutants.sh`; não cobre `CoreTiming` nem o JIT | `tools/wall-clock-harness/mutants.sh`, `tools/wall-clock-harness/run.sh` |
| `upload-staging-harness` | 7.11-B4: a guarda `texture_cache/upload_staging.h` com a lógica real de reuso do `StagingBufferPool` do Vulkan (`Request`, `FreeDeferred`, `GetStagingBuffer`, `TryGetReservedBuffer`, `GetCache`, `ReleaseLevel`, extraídos sem alteração)  | `tools/upload-staging-harness/pool.cpp` |

