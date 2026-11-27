# Handoff: planejador

Atualizado: 2026-11-26 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Papel por ora (usuário, 2026-11-26):** orquestrador e pré-revisor. O Neon faz os desenhos; eu despacho subagentes
  para codificar (`AGENTS.md` 2), pré-reviso a entrega lendo o código e rodando sondas, e passo ao revisor final.
- **Regras (`AGENTS.md` 4.1):** desempenho começa por experimento desligado por padrão; rigor na promoção.
- **Marco:** Ocarina a ~60 FPS (16,7 ms) embaixo da sacada; hoje ~31 ms com a base nova no `dev` e no `main` (32.221).
- **Programa estrutural** (`critical-path-study.md` 10; ordem em `plan.md` 1), reordenado pelos tetos (`9.4`, `9.5`,
  `10.24`, `10.28`): **E2** (`30,3 → 21,6 ms` teto; `~192–194 ms/s` de imposto `E↔R` nos dois jogos) em #1; **E5
  enxuto** (`36,6`/`44,2 ms/s` no ETL) em #2; **E3** e **E4** `parado` (`0,0 ms`). Cortes de 1 a 2 ms e PGO `parado`.
- **E1:** desenho de fecho de `10.36` pronto em `10.38` (barreira `EnterMapRequest` em 2 passos antes de `defer_unmaps`).
- **E2-1** no `dev` (`10.34`, A/B em `windows-pending.md`); **`E2-2`** fechado em `10.37.1–2` (`samples_budget`: ~55 ms/s FE, ~35–47 ms/s Ocarina).
- **D1 (`10.37.3`):** causa raiz fechada (100% entradas `early` sem `InvalidateGPUCache` antes) e desenho pronto.
- **Defeito deduzido:** `nvmap.cpp:211–222` (`front()` em lista vazia, `d_address` do handle errado), do upstream.

## 2. Leia antes de agir
- `critical-path-study.md` 9.5, 10.28 a 10.38; `draw-path-plan.md` 32.215 a 32.221; `debug-server.md`.

## 3. Aguardando validação
`windows-pending.md`: A/B de `E2-1` (Ocarina e FE); `tests.exe` (após `9af8682`); imagem do Ocarina (`capture_compat=on`);
Etapa 1 do `32.115`; jogos secundários; por último, SL-0 (PGO).

## 4. Passagens em aberto
- Planejador (subagentes): despachar fecho `E1` (`10.38`) e fix `D1` (`10.37.3`); após A/B de `E2-1`, despachar `E2-2` (`10.37.2`).
- Revisor: sem desenho/diff aberto (`inbox/reviewer.md`; próximos: diff de `10.38` fechando `E1`, `D1` e promoção de `E2`).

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
