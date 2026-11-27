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
- **E1:** `diag_ceiling` (`10.10`) e Parte B (`10.11`) aprovadas e conferidas em jogo (`10.24`); Parte A bloqueada só
  no último resíduo de endereço fixo reutilizado (`E1-A-B2`, `10.26`).
- **E2 (`10.29`, `10.31` fecha `10.30`):** `e2_draw_path=off|e2-1-state|e2-1|e2-2|e2-3` (`off` padrão, `AGENTS.md` 4.1);
  pronto para **`E2-1`** (trava única separável, `cbuf_dirty_mask`, `draw_topology`, página 4 KiB, sem memo de tabela).
- **D1:** `landings over held CPU writes` deu 45–110/relatório (`9.4`, `10.24`); checar antes de promover E5.

## 2. Leia antes de agir
- `critical-path-study.md` 9.5, 10.26, 10.28 a 10.31; `draw-path-plan.md` 32.215 a 32.221; `debug-server.md`.

## 3. Aguardando validação
`windows-pending.md`: `tests.exe` (após `9af8682`); A/B de `E2-1` (Ocarina e FE); imagem do Ocarina (`capture_compat=on`);
Etapa 1 do `32.115`; jogos secundários; por último, SL-0 (PGO).

## 4. Passagens em aberto
- Planejador (subagentes): resíduo de `10.26` no `dev` (`10.32`), na caixa do revisor; `E2-1` com subagente Opus, pré-revisar quando voltar.
- Revisor: sem desenho aberto (`inbox/reviewer.md`; próximo: delta final `E1-A-B2`; DS-1 em `f88febe`).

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
