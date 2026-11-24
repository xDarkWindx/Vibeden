# Handoff: planejador

Atualizado: 2026-11-24 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Regras (`AGENTS.md` 4.1):** desempenho começa por experimento desligado por padrão; rigor na promoção.
- **Rumo (`critical-path-study.md` 8):** o trabalho do E (23,3 ms) já é o quadro das referências de uma thread de trás;
  a distância é tempo morto. Hoje: Base `pin` 36 a 38 ms, Combo 37,4 ms, sem stats.
- **Plano SL medido, sem ganho de quadro (32.156):** cada política faz o que devia, mas a espera mudou de lugar duas
  vezes e a Base é limitada pelo E (32.157). As cinco seguem no `dev`, desligadas; promover ou apagar depois da BAL-M.
- **BAL e P-4 `retirado`, código fora:** no mesmo build o BAL empata, 37,6 contra 37,7 ms (32.166); a primeira leitura
  (32.164) comparava `Release` com `RelWithDebInfo` (32.165). **Conferir `BuildType` no `.info` antes de comparar.**
- **Espera (32.169, 32.170):** QR-1 `inline` zera o `Finish` da trás e o quadro não muda; a Frente dorme ~8 ms por quadro
  em canal suspenso, atrás do pouso `fenced` do SL-2. `macro_on_back=off` piorou, descartado. **Próxima ação:** ler a
  rodada de 32.170 (`at-once` com `qmdi`). **Trabalho (32.171):** trás 22,2 contra 13,7 ms do Fritchii v6.2; ordem:
  compute, entrega do draw à render, 3D fora do draw; desenhar só depois do teste da espera. Clang não é a diferença.
- **O usuário não quer rodadas de medida avulsas.** Não pedir partida sem motivo forte e sem juntar tudo numa.
- **Overlay com tempo por thread** (`measurement.md` 2.1) no `dev`, sem build do Windows. Decisão do usuário sobre custo
  do diagnóstico por camada: `plan.md` 4; estatísticas por nível `entregue` (`back-thread-split-plan.md` 3.38, 3.39).
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `critical-path-study.md` 8; `draw-path-plan.md` 32.156, 32.157, 32.167 a 32.171; `docs/logs/2026-11-24-qr1-aece14c/`.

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
