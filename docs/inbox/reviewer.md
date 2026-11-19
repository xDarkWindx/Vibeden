# Pedido em aberto ao revisor

Fila organizada em **5 partes independentes, na ordem** (peça ao revisor uma por vez ou em sequência; cada parte publica seu parecer na seção indicada de `draw-path-plan.md`, atualiza `validation-log.md` e `handoff-reviewer.md`, sem editar este arquivo). **Não tocar** na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).

---

## Parte 1 — Sétimo delta de E4 (`PD2-E4-B8`)

```text
Papel: revisor. Traga a ponta do `dev`.
Peça: PD2-E4-B8, diff; delta de PD2-E4-B8 sobre o parecer de `cbf345b1` (`draw-path-plan.md` 29.19).
Faixa: `a492f83..2ad9858` (código em `2ad9858`; conflito de `validation-log.md` limpo em `b2e68ba`). Classe: contrato.
Desenho ou fechamento: `draw-path-plan.md` 29.19 e 29.20. Relato: `draw-path-plan.md` 29.20.
Já rodou, não repetir: `validation-log.md`, linha de 2026-11-19 com `2ad9858` (frame-stats 385 ×3, 60/60 mutantes, msvc-check 0 achados com 2 `not checked` sem Boost). A fiação em `gpu_split.cpp` e `vk_rasterizer.cpp` não tem harness: confira por leitura ou sonda dirigida.
Mecânicas desde o último lote: nenhuma.
Resposta: modelo 4.4 de `docs/handoff-template.md` (`draw-path-plan.md` 29.21); a resposta é o commit do parecer.
```

---

## Parte 2 — `acquire_answer` com tabela publicada (`30.6`), `front_publish` e `POL-FLIP`

```text
Papel: revisor. Traga a ponta do `dev`.
Peça: acquire_answer (tabela publicada 30.6) + front_publish=back-idle + POL-FLIP, diff; nova.
Faixa: `96d65fd..fa20ac4` (tabela publicada: `f56eda0`, `139011c`, `f89df5e`), `e457196..59dceef` (`front_publish`: `e457196`, `219985a`, `34e9eff`) e `66f9a9b` (`POL-FLIP`). Classe: contrato (publicação entre frente e trás e virada de padrões no `dev`).
Desenho ou fechamento: `draw-path-plan.md` 30.6 e 30.7. Relato: `draw-path-plan.md` 30.6 e 30.7.
Já rodou, não repetir: `validation-log.md`, linhas de 2026-11-18/19 (`f56eda0..f89df5e`, `e457196..34e9eff`, `71204fc`, `66f9a9b`). Conferir em especial a corrida/visibilidade da `PublishedWords` entre trás e frente e a segurança de `POL-FLIP` (`noted`/`quiet`/`back-idle`) no `dev`.
Mecânicas desde o último lote: `c766d7f` (macro end como entrada própria do anel), `c1d0e40` (`CLH-FIX`, `command-list-harness` só em `tools/`).
Resposta: modelo 4.4 de `docs/handoff-template.md` (`draw-path-plan.md` 30.8); a resposta é o commit do parecer.
```

---

## Parte 3 — `PD2-E4e`: tabelas de handle postadas em `render_thread=on`

```text
Papel: revisor. Traga a ponta do `dev`.
Peça: PD2-E4e, diff; nova (tabelas de handle, arrays de cbuf e registros capturados por E e consumidos por R em `render_thread=on`).
Faixa: `c1d0e40..d96f89e` (código em `c60c7c0`, `d96f89e`). Classe: contrato (protocolo E→R e guarda de memória GPU-modified).
Desenho ou fechamento: `draw-path-plan.md` 31. Relato: `draw-path-plan.md` 31.1.
Já rodou, não repetir: `validation-log.md`, linha de 2026-11-19 com `c1d0e40..d96f89e` (frame-stats 386 ×3, 58/58 mutantes de `render_view.h`, msvc-check 0 achados com `--all-lines` nos dois `vk_*`). A fiação em `vk_graphics_pipeline.cpp`/`vk_rasterizer.cpp` não tem harness: confira por leitura.
Mecânicas desde o último lote: nenhuma.
Resposta: modelo 4.4 de `docs/handoff-template.md` (`draw-path-plan.md` 31.2); a resposta é o commit do parecer.
```

---

## Parte 4 — `PD2-E5`: catch-ups por entrada, clears e relatórios de amostras postados

```text
Papel: revisor. Traga a ponta do `dev`.
Peça: PD2-E5, diff; nova (catch-ups por entrada 4a; `Clear` e relatórios de amostras postados a R 4b; `WaitForIdle` e fences coalescidas mantidos síncronos).
Faixa: `981d9a1..4b7f6e4` (código em `9fa0c28`, `e6910a8`, `4b7f6e4`). Classe: contrato (ordenação E→R de clears/queries/draws no scheduler).
Desenho ou fechamento: `draw-path-plan.md` 32. Relato: `draw-path-plan.md` 32.1.
Já rodou, não repetir: `validation-log.md`, linha de 2026-11-19 com `981d9a1..4b7f6e4` (frame-stats 387 ×3, 67/67 mutantes de `render_view.h`, msvc-check 0 achados com `--all-lines` em `vk_rasterizer.cpp`). `PlayPosted`/`ClearOn` não têm harness: confira por leitura.
Mecânicas desde o último lote: nenhuma.
Resposta: modelo 4.4 de `docs/handoff-template.md` (`draw-path-plan.md` 32.2); a resposta é o commit do parecer.
```

---

## Parte 5 — `GPU-AFFINITY` e `JIT-CLOCK` (políticas opt-in)

```text
Papel: revisor. Traga a ponta do `dev`.
Peça: GPU-AFFINITY (`gpu_thread_placement=off|pin`) e JIT-CLOCK (`guest_counter_read=inline`), diff; nova.
Faixa: `746d747..86f8346` (`0c86780`, `86f8346`) e `bdee3a1..59b8855` (`b068033`, `59b8855`). Classe: localizada (duas opções opt-in sem mudar padrão nem contrato do CoreTiming/GPU).
Desenho ou fechamento: `draw-path-plan.md` 34.1 e 34.2. Relato: `draw-path-plan.md` 34.3 e 34.4.
Já rodou, não repetir: `validation-log.md`, linhas de 2026-11-19 com `746d747..86f8346` e `bdee3a1..59b8855` (policy-harness 102 casos O2/ASan+UBSan, mutantes novos 12/12 e 15/15, JIT real 6/6, msvc-check 0 achados). Conferir em especial o ramo `_WIN32` de `gpu_thread_placement.cpp` e o emissor x86-64 / `mul`+`div` / fallback em `a64_emit_x64.cpp`.
Mecânicas desde o último lote: nenhuma.
Resposta: modelo 4.4 de `docs/handoff-template.md` (`draw-path-plan.md` 34.5); a resposta é o commit do parecer.
```
