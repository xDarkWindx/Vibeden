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
- **A refatoração está pronta para o `dev` (2026-11-14).** Os dois bloqueantes do revisor foram reparados nesta branch
  (`cc9ec811`, `19a28463`, `441e89da`, relato `34544d8c`, `architecture-plan.md` 12.6.13 e 12.6.14). **Linha de
  integração: `07c6daec`** (branch local `refactor-for-dev`; no remoto, primeiro pai da ponta `631efc96` do `tempo`): é o
  `dev` `c6fb0b19` mais 35 commits, os 34 da refatoração (R1 a R5, R7 e o delta) sem nada da velocidade e o commit de
  fecho do planejador (seção 12.6.15 de lá com a correspondência de SHAs, `AGENTS.md` 6 e 11, item 24 da caixa do
  revisor). Conferida: `msvc-check` 62 de 62 e 0 achados, `code_index`, `policy-harness`, impressão digital OK. Avançar o
  `dev`: `git push origin 07c6daec:dev` enquanto o `dev` estiver em `c6fb0b19`; se ele andar, refazer os cherry-picks
  (lista em 12.6.15). **Quem empurra é decisão do usuário** (perguntado, sem resposta ainda); esta sessão não tocou no
  `dev`. Depois disso a `speed` e o `dev` têm os mesmos blocos com SHAs diferentes: a rodada de velocidade segue na
  `speed` e, na hora de ir ao `dev`, entram só os commits dela.
- **O V1 da velocidade** foi parado antes de escrever código; o desenho está em `speed-round.md` V1.2 e o coder é
  relançado depois da integração.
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
