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
- **A refatoração está no `dev` (usuário: "joga na dev", 2026-11-14).** `origin/dev` avançou por fast-forward de
  `c6fb0b19` a **`07c6daec`**: os 34 commits de R1 a R5, R7 e do delta de R1-B1 e R5-B1, mais o commit de fecho
  (`architecture-plan.md` 12.6.15 de lá: correspondência de SHAs, o que foi conferido, o que fica aberto e com quem).
  A `speed` tem os mesmos blocos com outros SHAs; **daqui em diante só os commits da rodada de velocidade são desta
  linha**, e são eles que entram no `dev` quando for a hora (por cherry-pick, como a refatoração entrou). Aberto no
  `dev`, com quem cuida dele: o parecer do delta (item 24 da caixa do revisor), 7.9-B9 em
  `ir_opt/global_memory/address_tracking.cpp`, o primeiro build MSVC. Quando 7.9-B9 for consertado lá, trazer o mesmo
  commit para cá.
- **Dono do desempenho (usuário, 2026-11-14: "o outro planejador está cuidando só dos detalhes para jogar as adaptações
  para o Zelda rodar e a refatoração para a main; o trabalho agora é de performance e você tem toda a liberdade"):** a
  ordem do trabalho de desempenho passa a ser desta linha. O mapa do `perf-ledger.md` (M.1 a M.2.1) continua sendo a
  base medida e é lido antes de desenhar qualquer item (`speed-round.md` V8.2); a ordem vigente fica em
  `speed-round.md` V8.2 até a integração, quando volta para o mapa. Não muda: push no `dev` e no `main` só por ordem
  do usuário.
- **Estado no fim de 2026-11-14 (segunda rodada pedida, `speed-round.md` W.2):** padrão do V1 de volta a `force`
  (`bee98525`); V7 passo 1, V8.3 (memo do tamanho contíguo) e V9 (modo `quiet`) `entregue` e lidos pelo planejador
  (V7.5, V8.5, V9.3); nada disso compilado pelo MSVC. Próximo: o estudo do caminho do draw e das escritas de
  registrador (V10.1), que são 30 dos 42 ms da trás na sacada; depois C-3 pelo pré-desenho de `ocarina-walk-design.md`
  40. O limite de uso do modelo dos codadores estourou às ~17h UTC de 2026-11-14 (volta às 17h50 UTC); o agente do
  codador tinha fechado as duas entregas antes.
- **Agora (2026-11-14, depois da primeira rodada do usuário; `speed-round.md` W.1):** o MSVC compilou V1 a V4
  (`cf460d17`). **O V1 quebra a imagem do Ocarina** (o brilho varia): `retirado`, padrão de volta a `force` (V1.5); V6
  `parado`. **Com o V1 fora, o pacote não ganha FPS sobre o `dev`** na sacada (19,1 contra 19,5 FPS, 16,9 µs por draw
  nos dois). V2.1 e V3 ficam (sem defeito, sem ganho demonstrado); V4 (medida) funciona e mostrou que a cauda da
  partida quente quase não é shader; V7 passo 1 `entregue` e lido (V7.5), fica na branch até o revisor ver.
  **Próximo passo: escolher pelo perfil de CPU** (pedido ao usuário: 30 s na sacada com o `dev`), não por mensagem de
  commit da referência. **Devido antes de passar ponta nova:** trazer o `dev` para a `speed` (merge; o `dev` tem a
  revisão de tradução 8, Stats-B1 e, quando sair, os níveis do relatório de `back-thread-split-plan.md` 3.29: as linhas
  que esta branch acrescentou ao `Report` e ao `perf_report.py` se adaptam a ele), com `RECORD_REVISION` acertada para o
  cache continuar na versão do `dev`, e a impressão digital regenerada. Cruzamento de CSV com log só com a origem que o
  `perf_report.py` imprime. Para quem cuida do `dev`: o `command-list-harness` não compila desde `84c9e69c`
  (`speed-round.md` V1.3), preexistente e fora desta linha.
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
