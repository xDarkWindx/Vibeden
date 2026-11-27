# Handoff: planejador

Atualizado: 2026-11-27 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Papel por ora (usuário, 2026-11-26):** orquestrador e pré-revisor. O Neon faz os desenhos; eu despacho subagentes
  para codificar (`AGENTS.md` 2), pré-reviso a entrega lendo o código e rodando sondas, e passo ao revisor final.
- **Regras (`AGENTS.md` 4.1):** desempenho começa por experimento desligado por padrão; rigor na promoção.
- **Marco:** Ocarina a ~60 FPS (16,7 ms) embaixo da sacada; hoje ~30 ms (`10.28`, `10.39`).
- **Programa estrutural** (`critical-path-study.md` 10; `plan.md` 1): **E1** `aprovado` (`10.43`); **E2** em #1; **E5
  enxuto** em #2 (`OnCPUWrite` `800–940 ms/s` no FE); **E3** e **E4** `parado` (`0,0 ms`). Cortes 1–2 ms e PGO `parado`.
- **E2:** `E2-1` medido (`10.39`: trava única `e2-1` aposentada; `e2-1-state` julgado com `E2-2`); **`E2-2`** no codador
  (`10.40`, `e2_samples_budget`); **`E2-3`** contrato pronto (`10.48`, `e2_buffer_handoff`, independe de D1/E5).
- **D1 (`10.47`):** delta fechando `D1-B1` (duas janelas) e `D1-D1` (chave temporária + dono do `TickFrame`) pronto.
- **Defeito deduzido:** `nvmap.cpp:211–222` (`front()` em lista vazia, `d_address` do handle errado), do upstream.

## 2. Leia antes de agir
- `critical-path-study.md` 9.5, 10.39 a 10.48; `draw-path-plan.md` 32.215 a 32.221; `debug-server.md`.

## 3. Aguardando validação
`windows-pending.md`: após `E2-2` + delta `D1`, A/B de `E2-2` (sozinho e com `e2-1-state`) e conferência `D1`
(`trap-early-check` + chave temporária); `tests.exe` após link de `native_interpolation` (`9af8682`); resto da lista.

## 4. Passagens em aberto
- Planejador (subagentes): receber `E2-2` (`10.45`), despachar delta `D1` (`10.47`) e **`E2-3`** (`10.48`).
- Revisor: sem diff aberto (`inbox/reviewer.md`; próximos: delta de `D1` `10.47` e promoção de `E2` após A/B).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`,
  `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Ocarina: só se compara embaixo da sacada com embaixo da sacada (desde `191f87a1`). Conferir `BuildType` no `.info`.
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (aciona `LendReason::Diagnostic`).
- `diag_skip` zera as queries e corta ~27% dos draws: é teto, não previsão.
- As referências (`xFritchx` `fritchii-v6`, `xLichx` `nx2`) pedem `add_repo` e um clone raso por sessão.
- Não pedir bateria de abrir e fechar jogos (usuário, 2026-11-26): confere-se no log das partidas normais.
- Script de edição que pode falhar não se encadeia com `;` antes do commit: um passo por vez.
