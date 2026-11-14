# Handoff da branch `speed` (linha paralela ao `dev`; era a `refactor-lowering` local)

Atualizado: 2026-11-14 (manhã). Estado e ponteiros desta linha, só. Existe porque o usuário passou o `dev` ao revisor e a
outro planejador (2026-11-14: "revisor e outro planejador vão cuidar da dev… decida o próximo passo agressivo aqui nesta
branch") e dois planejadores não editam o mesmo `handoff-planner.md`. Quem trabalha aqui lê `AGENTS.md`, este arquivo e o
doc do item; não edita `handoff-planner.md` nem `windows-pending.md` (são do `dev`).

## 1. Agora

- **O que a branch é:** o `dev` `b5ebb5b7` mais os blocos de refatoração R1 a R5 e R7
  (`architecture-plan.md` 12.6.1 a 12.6.13; SHAs depois do rebase em 12.6.12). A tradução não mudou em nenhum bloco
  (impressão digital do zip, digest `1c938d85`). Nada da branch foi compilado pelo MSVC.
- **Onde está no remoto:** `origin/speed` (nome dado pelo usuário em 2026-11-14; push comum, sem `--force`). A branch
  local chama `speed` e acompanha `origin/speed`. O usuário compila uma ponta com `vibeden.ps1 pai -Commit <sha>` (a
  segunda árvore), o que dá o A/B contra o `dev` no mesmo dia sem mexer na árvore principal. **Não rebasear a `speed`
  depois de publicada** (pediria reescrever o remoto, que o sistema de permissões recusa): se precisar de algo novo do
  `dev`, decidir na hora (merge do `dev` na `speed`, que não vai ao `dev`, ou branch nova) e registrar aqui. O
  `origin/tempo` guarda pontas anteriores desta linha atrás de commits de merge; não é mais preciso atualizá-lo.
- **Limpeza do remoto (usuário, 2026-11-14):** ficam `speed`, `dev`, `main` e `tempo`; as outras 19 branches foram
  auditadas e podem ser apagadas (`docs/history/branch-archive-2026-11-14/README.md`, com os três patches que só
  existiam nelas). Quem apaga é o usuário.
- **ORDEM DO USUÁRIO (2026-11-14): antes de seguir na velocidade, terminar a refatoração para ela poder ir ao `dev`.**
  O que falta: os dois bloqueantes do revisor, R1-B1 (a impressão digital aceita execução fatal) e R5-B1 (o resumo de
  saúde esconde degradação de outro pipeline), fechados em `architecture-plan.md` 12.6.13 e em implementação; depois, a
  linha de integração: os commits de R1 a R5 e R7 e dos reparos, **sem** os da rodada de velocidade, por cima do `dev`
  do momento (renumerar as seções 12.6.x que colidirem com o 12.6.11 do revisor; trazer o conserto de 7.9-B9 para
  `ir_opt/global_memory/address_tracking.cpp` se ele já existir no `dev`), conferida (`msvc-check`, impressão digital,
  `code_index`, `policy-harness`). O V1 da velocidade foi parado antes de escrever código e volta depois.
- **Decisão do passo agressivo (planejador, 2026-11-14, depois de reler `perf-ledger.md` M.1 a M.2.1, 5, 6 e 6.1,
  `future-optimizations-plan.md`, `ocarina-walk-design.md` 30 e 37 e `native-shader-gaps.md` S16.43):** abrir aqui, já,
  a **rodada de velocidade**, sem esperar o `main`, como um **pacote de portes da referência com ganho medido**, num
  build só, cada um atrás de política. Motivo: a referência roda a mesma cena do Ocarina com o mesmo trabalho por
  quadro a 42 a 45 FPS contra os nossos ~28 (`perf-ledger.md`, A1), tem a mesma divisão frente/trás e chegou lá por
  uma pilha de correções pequenas com número (submits vazios, reports e fences sem alocação, dreno de `FenceRelease`,
  escrita de registrador repetida, coletor de texturas, apagar imagem); nós só portamos as de imagem. O `dev` fica
  estável para a rodada da sombra; o risco fica aqui. Doc do item: `docs/speed-round.md` (a criar com o levantamento).
- **Ordem:** (1) levantamento de leitura dos candidatos contra a ponta da referência e contra esta árvore (subagente),
  conferido pelo planejador; (2) desenhos curtos por grupo em `speed-round.md`; (3) codador por grupo, um por vez;
  (4) no mesmo build, a medida de carga e engasgo de shader (P7 de `perf-ledger.md` 4), que é a prioridade que o usuário
  deu para a rodada e decide o passo seguinte (tradução fora da thread da GPU, pré-compilação); (5) ponta guardada no
  `tempo` e roteiro de A/B contra o `dev` para o usuário.
- **Alvo, dito como hipótese:** Ocarina parado na saída da cabana de ~28 para 33 FPS ou mais com o primeiro pacote; o
  número de cada item é o que o commit da referência diz, numa RTX 4080, e só a nossa medida vale.

## 2. Leia antes de agir

- `docs/perf-ledger.md`: M.1 (onde o tempo vai), M.2 (a fila), 6 e 6.1 (os portes candidatos), 0 e 3 (métricas).
- `AGENTS.md` 4 (orçamento, forks primeiro, políticas), 4.1 e 7.

## 3. Aguardando validação

- Tudo da branch espera o primeiro build MSVC. O que cada bloco precisa mostrar: `architecture-plan.md` 12.6.6 (R5) e os
  relatos 12.6.1 a 12.6.9.

## 4. Decisões vigentes desta linha

- A branch só anda por cima do `dev` (rebase, sem merge); a integração é decisão de quem cuida do `dev`.
- Fecham a refatoração do portão do `main`: R1 a R5 e R7. R6, R8 a R12 ficam para depois (12.6.10).
