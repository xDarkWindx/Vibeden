# Handoff: planejador

Atualizado: 2026-11-26 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Papel por ora (usuário, 2026-11-26):** orquestrador e pré-revisor. O Neon faz os desenhos; eu despacho subagentes
  para codificar (`AGENTS.md` 2), pré-reviso a entrega lendo o código e rodando sondas, e passo ao revisor final.
- **Regras (`AGENTS.md` 4.1):** desempenho começa por experimento desligado por padrão; rigor na promoção.
- **Marco:** Ocarina a ~60 FPS (16,7 ms) embaixo da sacada; hoje ~31 ms com a base nova no `dev` e no `main` (32.221).
- **Programa estrutural** (`critical-path-study.md` 10; ordem em `plan.md` 1), por causa e consequência: E0 capturas e
  E1 ciclo de vida e poda; E5 coerência fora da trava; E3 corte de lista; E4 leitura de volta; E2 trás e render por
  último. Régua das fases de fundação: 10.3. Cortes de 1 a 2 ms e PGO `parado` até o fim dele.
- **E1 `desenho fechado`** (`critical-path-study.md` 10.7, fecha 10.6 e aposenta `antigo`): pronto para despachar
  subagentes (Parte A + Parte B, `inbox/coder.md`) e pré-revisar. Próximo desenho do Neon: **E5**.
- **Em curso:** subagente Sonnet na sonda `diag_ceiling=early-no-flush` (worktree próprio); **próxima ação:**
  pré-revisar a entrega (diff, harnesses, `msvc-check`), despachar E1 e passar ao revisor final.
- **E0:** capturas de CPU e ETL precisam de admin, ficam com o usuário; o testador faz só a `medio` e os tetos.
- Quando E0 chegar: ler pelo 9.2, anotar o peso de cada fase e a base de medida, e a linha de corte de E2.
- **D1:** o contador sai na `medio` de E0 (`windows-pending.md`).
- **Overlay com tempo por thread** (`measurement.md` 2.1) no `dev`. Bloqueio: nenhum.

## 2. Leia antes de agir
- `critical-path-study.md` 9 e 10; `draw-path-plan.md` 32.209 a 32.221 (ciclo de vida e base nova); `debug-server.md`.

## 3. Aguardando validação
`windows-pending.md`: E0 e o D1 (testador); imagem do Ocarina com `capture_compat=on`; Etapa 1 do `32.115`; VM-1 por
modo; FE `acquire_answer=verify`; jogos secundários; por último, SL-0 (PGO).

## 4. Passagens em aberto
- Para codador: (1) sonda de teto limpa `diag_ceiling=early-no-flush`; (2) **E1** (Parte A + Parte B, `10.7`) em `inbox/coder.md`.
- Para revisor: sem desenho aberto (`inbox/reviewer.md`; próximas revisões: diffs de `diag_ceiling` e E1; DS-1 em `f88febe`).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`,
  `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Ocarina: só se compara embaixo da sacada com embaixo da sacada (desde `191f87a1`). Conferir `BuildType` no `.info`.
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (aciona `LendReason::Diagnostic`).
- `diag_skip` zera as queries e corta ~27% dos draws: é teto, não previsão.
- As referências (`xFritchx` `fritchii-v6`, `xLichx` `nx2`) pedem `add_repo` e um clone raso por sessão.
- Script de edição que pode falhar não se encadeia com `;` antes do commit: um passo por vez.
