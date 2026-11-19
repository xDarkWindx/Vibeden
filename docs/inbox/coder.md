# Pedido em aberto ao codador

Fila organizada em **6 partes independentes** (peça ao codador uma por vez, na ordem; cada uma gera commits pequenos,
compiláveis e prontos para `git bisect`, sempre trazendo a ponta atual do `dev` antes de começar). **Não tocar** na
frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `tools/qt-library-harness/`).

---

## Parte 1 — Virar os 3 padrões ganhadores no `dev` (`POL-FLIP`)

```text
Papel: codador. Traga a ponta do `dev`.
Item: POL-FLIP, virar padrões de front_publish, acquire_answer e native_acquire_fences no dev.
Classe: mecânica, porque os três modos já existem e ganharam na rodada 71204fc.
Especificação: `draw-path-plan.md` 30.7 (padrões novos no `dev`: `front_publish=back-idle`, `acquire_answer=noted`, `native_acquire_fences=quiet`; manter `batch`, `drain` e `force` selecionáveis; atualizar `docs/env-switches.md` e `policy-harness`/`scenarios.py`).
Não fazer: mudar lógica das políticas nem tocar em UI.
Pare: no fim da entrega; ou antes, se algum teste existente exigir o padrão antigo sem explicação.
Resposta: modelo 4.2.
```

---

## Parte 2 — Consertar `command-list-harness` no `dev` (`CLH-FIX`)

```text
Papel: codador. Traga a ponta do `dev`.
Item: CLH-FIX, consertar command-list-harness para compilar e passar no dev.
Classe: localizada, porque atualiza fakes e integração de um harness existente sem mudar o emulador.
Especificação: `draw-path-plan.md` 33 (atualizar `tools/command-list-harness/fakes/`, `extract.py` e `integration.cpp` para `dma_pusher.cpp`, `gpu_split.cpp` e `puller.cpp` atuais; rodar `run.sh` em o2/asan/tsan e `mutants.py` até 0 sobreviventes).
Não fazer: alterar `src/` (nem `src/yuzu/`); nada além do harness.
Pare: no fim da entrega; ou antes, se encontrar defeito real em `src/` (relate e devolva ao planejador).
Resposta: modelo 4.2.
```

---

## Parte 3 — PD-2 E4e: postar draws com tabelas de handle em `render_thread=on` (`PD2-E4e`)

```text
Papel: codador. Traga a ponta do `dev`.
Item: PD2-E4e, postar draws com tabelas de handle (CbufArray, Table, Record) em render_thread=on.
Classe: contrato, porque estende o contrato de captura E->R entre TryPostDraw e ConfigureSplitImpl sob render_thread=on.
Especificação: `draw-path-plan.md` 31 (estender `HandleCapture` em `render_view.h` com blocos/registros; capturar em `TryPostDraw` fora de locks para `CbufArray`, e para `Table`/`Record` limpos via `IsRegionGpuModified`; tabela GPU-modified empresta com `LendReason::HandleTableGpuModified`; `RHalf` consome captura em `Read` e compara em `Compare`/`verify`; testes + mutantes + `frame-stats-harness` O2/ASan/TSan + `msvc-check`).
Não fazer: chamar `DownloadMemory` em `TryPostDraw` ou em R; mexer em `render_thread=off/lent` ou em UI.
Pare: no fim da entrega; ou antes, se `RHalf` precisar de `buffer_cache` ou `IsRegionGpuModified` criar risco de `PD2-E4-B2`.
Resposta: modelo 4.2.
```

---

## Parte 4 — PD-2 E5: contar `CatchUpRender` por origem e postar operações fora de draw (`PD2-E5`)

```text
Papel: codador. Traga a ponta do `dev`.
Item: PD2-E5, contagem por origem de CatchUpRender e pacotes E5 (WaitForIdle, Clear, SignalFenceCoalesced*, Query).
Classe: contrato, porque amplia a fila da RenderThread com pacotes fora de draw preservando ordem FIFO, SubmitGate e CappedTicks.
Especificação: `draw-path-plan.md` 32 (Passo 4a em commit próprio: enum `CatchUpSite` + contadores na linha `Render thread`; Passo 4b em commits incrementais: pacotes `WaitForIdle`, `Clear`, `SignalFenceCoalesced*` e `Query` assíncrona no `PostedSlot`/`Channel`, mantendo `CatchUpRender(site)` para casos síncronos ou que toquem `buffer_cache`; testes + mutantes de `render-thread-mutants.py` + `frame-stats-harness` O2/ASan/TSan + `msvc-check`).
Não fazer: tomar `buffer_cache.mutex` em R; quebrar qualquer invariante PD2-E4-B1..B8; tocar em UI.
Pare: no fim da entrega; ou antes, se algum dos 4 chamadores tiver dependência oculta em `buffer_cache`/E que exija síncrono (mantenha `CatchUpRender(site)` para esse caso, documente e siga com os demais).
Resposta: modelo 4.2.
```

---

## Parte 5 — Afinidade das threads da GPU (`GPU-AFFINITY`)

```text
Papel: codador. Traga a ponta do `dev`.
Item: GPU-AFFINITY, política gpu_thread_placement=off|pin (padrão off).
Classe: localizada, porque isola o cálculo de máscaras em cabeçalho puro e aplica na criação das threads GPU no Windows.
Especificação: `draw-path-plan.md` 34.1 (cabeçalho puro `src/video_core/gpu_thread_placement.h` + testes e mutantes; política L4 `gpu_thread_placement=off|pin` padrão `off` em `docs/env-switches.md` e `policy-harness`; fiação Win32 na criação de `GPU`, `GPUBack` e `RenderThread` com log das máscaras ou motivo de fallback; `msvc-check`).
Não fazer: ligar `pin` por padrão; `if` por jogo; tocar em UI.
Pare: no fim da entrega; ou antes, se houver lacuna de contrato ou ambiguidade de topologia.
Resposta: modelo 4.2.
```

---

## Parte 6 — Relógio `CNTPCT` inline no Dynarmic x86_64 (`JIT-CLOCK`)

```text
Papel: codador. Traga a ponta do `dev`.
Item: JIT-CLOCK, modo inline de guest_counter_read no Dynarmic x86_64 (padrão segue plain).
Classe: localizada, porque adiciona um modo selecionável na política existente sem mudar o padrão nem o contrato do CoreTiming.
Especificação: `draw-path-plan.md` 34.2 (adicionar `inline` em `guest_counter_read=plain|fenced|inline`, padrão continua `plain`; emitir `rdtsc` + conversão linear no backend x86_64 do Dynarmic com fallback explícito e logado se não aplicável; atualizar `docs/env-switches.md`, `policy-harness` e testes da conversão; no relato, apontar por leitura de código por que o Core 0 dispara 6–7M/s de `slow reads` em `cached pages`, sem editar `page_table`).
Não fazer: mudar padrão de `guest_counter_read`, editar `page_table` ou tocar em UI.
Pare: no fim da entrega; ou antes, se a escala/offset do `CoreTiming` não puder ser lida com segurança sem barreira do código JIT.
Resposta: modelo 4.2.
```
