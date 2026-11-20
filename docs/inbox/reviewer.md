# Pedido em aberto ao revisor

Revisão de desenho (rodada única, classe: contrato) do **Lote 1** em `docs/draw-path-plan.md` **32.20** (acordo `ConversaDefinitiva.md` Rodadas 1–4, 5 itens / 5 commits, Bloco 2 primeiro):
1. `C3-E1`: estender `acquire_answer=noted` para `AcquireEqual` (`OpSupported` / `Meets` em `acquire_answer.h`, liberando a válvula de 1 ms em `OnPoll` para os `~985/s` polls) + `puller.cpp`.
2. `C3-E2`: anotar releases de inline QMD (`method == 0x107`, ~90% dos QMDs no perfil base, 64 words já em `fs.registers[0xc8..0x107]` — zero leitura de memória do guest, `C3-B1` preservado) em `ReleaseNotes` (`Known` para QMD absoluto + `KnownAdd` restrito a `AcquireGequal` para `QMD add`), com `bound_targets` (`QueryAtDevice` / `AddU32AtDevice`) fechando `C3-B2`.
3. `PD2-E5-M1`: política `macro_query_reads=exact|stale` (padrão `exact`) + `MacroQueryReadScope` + `MarkRenderTarget` em `RenderPages::Marks` (com guarda `GuardStable` / `rt_marking_uncertain`) + `DecideMacroQueryRead` em `FlushRegion`.
4. `PD2-E5-B5`: `FragmentBarrier` postado como `PacketKind` + `TiledCacheBarrier` no-op sem `CatchUpRender`.
5. `PD2-E5-D1`: diagnóstico barato sob `BackStats::Enabled()` — tempo dormido em `Park` (por site) e em `BackLoopImpl` + contador `IsOcclLeanDraw`.

Se aprovado, vai direto ao codador para fechar o Lote 1 inteiro num único build Windows.
