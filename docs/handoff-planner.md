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
- **E1:** sonda `diag_ceiling` (10.4), Parte B poda 45 → 25 (10.8) e Parte A ciclo de vida (10.9) no `dev`, com
  pré-revisão e na caixa do revisor final. Falta: parecer e a bateria de Windows (`windows-pending.md`). Os mutantes
  velhos de 10.8 foram consertados (as quatro baterias rodam inteiras); lacuna de cobertura conhecida: os laços 0x107 e
  0xae a 0xb0 de `KeplerCompute::FrontCallMultiMethod` não têm caso que os derrube.
- **Próximo desenho do Neon:** E5. **E0:** perfil de CPU e ETL com o usuário (admin); `medio` e tetos com o testador.
- Quando E0 chegar: ler pelo 9.2 (peso de cada fase, base de medida, linha de corte de E2). D1 na `medio` de E0.

## 2. Leia antes de agir
- `critical-path-study.md` 9 e 10; `draw-path-plan.md` 32.209 a 32.221 (ciclo de vida e base nova); `debug-server.md`.

## 3. Aguardando validação
`windows-pending.md`: E0 e o D1 (testador); imagem do Ocarina com `capture_compat=on`; Etapa 1 do `32.115`; jogos
secundários; por último, SL-0 (PGO).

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
- Não pedir bateria de abrir e fechar jogos (usuário, 2026-11-26): confere-se no log das partidas normais.
- Script de edição que pode falhar não se encadeia com `;` antes do commit: um passo por vez.
