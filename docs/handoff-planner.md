# Handoff: planejador

Atualizado: 2026-11-25 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Regras (`AGENTS.md` 4.1):** desempenho começa por experimento desligado por padrão; rigor na promoção.
- **Rumo (`critical-path-study.md` 8):** o trabalho do E (23,3 ms) já é o quadro das referências de uma thread de trás;
  a distância é tempo morto. Hoje: Base `pin` 36 a 38 ms, Combo 37,4 ms, sem stats.
- **Plano SL medido, sem ganho de quadro (32.156):** cada política faz o que devia, mas a espera mudou de lugar duas
  vezes e a Base é limitada pelo E (32.157). As cinco seguem no `dev`, desligadas; promover ou apagar depois da BAL-M.
- **BAL e P-4 `retirado`, código fora:** no mesmo build o BAL empata, 37,6 contra 37,7 ms (32.166); a primeira leitura
  (32.164) comparava `Release` com `RelWithDebInfo` (32.165). **Conferir `BuildType` no `.info` antes de comparar.**
- **Ordem aprovada (32.178, usuário, 2026-11-25):** (1) a espera de GPU no acquire (teto 30,1 ms, trás a 91%): `deliver`
  (32.177) e `report_fences` (32.175); (2) BAL de volta e `list_draw_on_back` (32.180); (3) lotes A e B de trabalho da
  trás (32.171). Passos 1 e 2 no `dev`, desligados, sem Windows. **Próxima ação:** ler a rodada única (`windows-pending`),
  fixar a base e pedir os lotes A e B; `dlv` longe de 30 a 31 ms reabre o SL-2 seletivo (objeções em 32.177).
- **O usuário não quer rodadas de medida avulsas.** Não pedir partida sem motivo forte e sem juntar tudo numa.
- **Overlay com tempo por thread** (`measurement.md` 2.1) no `dev`, sem build do Windows. Decisão do usuário sobre custo
  do diagnóstico por camada: `plan.md` 4; estatísticas por nível `entregue` (`back-thread-split-plan.md` 3.38, 3.39).
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `critical-path-study.md` 8; `draw-path-plan.md` 32.156, 32.157, 32.171 a 32.180; `debug-server.md`; `docs/logs/2026-11-24-qr1-aece14c/`.

## 3. Aguardando validação
`windows-pending.md`: custo do `stats=1`; Etapa 1 do `32.115`; VM-1 por modo; FE `acquire_answer=verify`; Bananza; Nsight
`capture_compat=on`; por último, SL-0 (PGO; `plan.md` 4).

## 4. Passagens em aberto
- Para codador: nada (`inbox/coder.md`).
- Para revisor: nada (`inbox/reviewer.md`).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`,
  `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (aciona `LendReason::Diagnostic`).
- O perfil `095547` está arquivado como `base-pin-keep`, mas rodou com `uniform_stream_reuse=off`.
- `diag_skip` zera as queries e corta ~27% dos draws: é teto, não previsão. Combo com `gpu_written_lists=off` piora.
- As referências (`xFritchx` `fritchii-v6`, `xLichx` `nx2`) pedem `add_repo` e um clone raso por sessão.
