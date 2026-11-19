# Pedido em aberto ao codador

Fila organizada em **6 partes independentes** (Partes 3 e 4, `PD2-E4e` e `PD2-E5`, entregues: `draw-path-plan.md` 31.1 e 32.1) (peça ao codador uma por vez, na ordem; cada uma gera commits pequenos,
compiláveis e prontos para `git bisect`, sempre trazendo a ponta atual do `dev` antes de começar). **Não tocar** na
frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `tools/qt-library-harness/`).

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
