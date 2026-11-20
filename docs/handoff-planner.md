# Handoff: planejador

Atualizado: 2026-11-20 · `dev` no commit deste handoff · todas as frentes fora de UI (UI `ui/temas-v1` é de outra sessão)

## 1. Agora
- Lido o parecer `32.41` (`7e0e5d8e`): confirmou que o Lote 3 corrigido (`32.40` parte 1) segue ao codador e fechou as 4 lacunas `LW-2-B1` 1–4 do desenho próprio de `LW-2`, abrindo 2 `[B]` (`LW2-B1` escritores fora de `NoteGpuWrite` e `LW2-B2` visibilidade após `cut_target`) e 2 `[D]` (`LW2-D1`, `LW2-D2`).
- Publicado em `docs/draw-path-plan.md` `32.42` o **delta do desenho próprio de `LW-2`** e despachado em `docs/inbox/reviewer.md`:
  1. **`LW2-B1`:** núcleo puro `list_page_copies.h` + ponto único `NoteListPageBufferMutation` em `BufferCache<P>` cobrindo todos os escritores verificados (`MarkWrittenBuffer`, `DMACopy` sobre todo o destino, `DMAClear`, `InlineMemoryImplementation`, `UploadMemory`, `DiscardWrite`, `WriteMemory`/`NoteCpuWriteApplied`, `DeleteBuffer`/`Clear`), `scheduler.Flush()` fora de `buffer_cache.mutex` (`PD2-E4-B2`), `if constexpr (USE_MEMORY_MAPS && !IS_OPENGL)`, e 1 teste por caminho no `gpu-written-lists-harness`.
  2. **`LW2-B2`:** saída (a) exata recomendada em `32.41` — mantém `split.Drain()` em `dma_pusher.cpp:510` (sem `list_copy_mutex` nem `LastListProducerPosition` neste passo), trocando só `DownloadMemory` + `Finish()` por `list_page_copies` + `WaitSubmittedListCopyTick` (`MasterSemaphore::Wait`) + `InvalidateStaging`, lendo `staging.mapped_span` sem mexer em `gpu_modified_ranges`, e `gpu_list_reads=verify` com `allow_producer_copies = false` no ramo de referência.
  3. **`LW2-D1`/`LW2-D2`:** contadores `copy_flushes`, `copy_pages`, `copy_hits`, `copy_fallbacks_*`, `copy_wait_ticks` em `BackStats::shared.gpu_lists`, e critério de pronto no Windows medindo quanto do `Finish()` (67–72 ms/s) vira espera de tick.
- Próximo passo: revisor fecha o delta `32.42` de `LW-2`; codador implementa em paralelo os 4 itens já aprovados do Lote 3 (`inbox/coder.md`).
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.40–32.42: Lote 3, parecer `32.41` e delta `32.42` de `LW-2`.
- `inbox/coder.md` e `inbox/reviewer.md`: pedidos abertos para codador e revisor.

## 3. Aguardando validação
`windows-pending.md`: spans do `E` lado a lado nos logs `112520` vs `112720` (sem build); 1 rebuild após o Lote 3; FE `acquire_answer=verify`; Bananza; Nsight `capture_compat=on`.

## 4. Passagens em aberto
- Para codador: **Lote 3 corrigido (`32.40` parte 1: `BC-U1-R`, `PD2-E5-G1`, `PD2-E5-I2`, `BC-S1`)** · `inbox/coder.md`.
- Para revisor: **Delta do desenho próprio de `LW-2` (`32.42`: fecha `LW2-B1` e `LW2-B2`)** · `inbox/reviewer.md`.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Decisões de FPS no Zelda devem ser medidas **sem** `EDEN_BACK_THREAD_STATS` (a sonda custa ~1 FPS).
