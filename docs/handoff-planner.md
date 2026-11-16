# Handoff: planejador

Atualizado: 2026-11-14 · `dev` no commit deste handoff · `main` em `85beb24`

A ordem, o que se espera de cada papel, as decisões vigentes e o que foi retirado estão em `plan.md`. Aqui fica só o
que a sessão seguinte do planejador precisa para continuar.

## 1. Agora

- Em curso: ajuste das command lists com o codador (`inbox/coder.md`; 15.36 com 15.38). Depois: ler a entrega, diff
  ao revisor, Ocarina na sacada com `cut` (sem as pedras?). Em seguida o custo do Bananza (~28%): filtro do Fritchii.
- Revisor: pedido 38 (`tools/docs-check`), depois 43 (diff de V10.7) e os diffs da rodada de velocidade.
- Desempenho (planejador de desempenho): meta Ocarina a 60 FPS (`draw-path-plan.md` 16; perfil relido em 17; mapa do draw, cortes locais e fila em 18). No `dev`, ligados por padrão: `held_write_answer=mirror`, `macro_memory_reads=snapshot` (14.4), `draw_shortcuts` (18.2, 18.4). Medidas que decidem a ordem de 18.3: `diag_skip` (16.1), UM-1 (`unified-memory-plan.md` 4.2), ID-0 e a linha `Draw shortcuts`. Esperam build do usuário; revisão em lote no fim.

## 2. Leia antes de agir

- `plan.md`: a ordem e quem espera o quê.
- `perf-ledger.md` M.1 e M.2: onde o tempo vai e a fila de desempenho.
- `findings.md`: o que já foi pesquisado e medido, antes de pesquisar de novo.

## 3. Aguardando validação

`windows-pending.md` (lugar único do lote do Windows).

## 4. Passagens em aberto

`plan.md` 3.

## 5. Decisões vigentes

`plan.md` 4.

## 6. Aberto

`backlog.md`.

## 7. Retirado

`plan.md` 5.

## 8. Armadilhas desta tarefa

- Antes de concluir a causa de um custo, ache o caminho no código e a regra que recusa (`gpu-contract-inventory.md`
  7.10.31; `native-shader-gaps.md` S13.39).
- Opção do emulador muda o que o jogo faz (`GPU Clocks`, 7.10.32; configuração por jogo, 7.11.15): confira o `.info`
  antes de comparar duas partidas.
- Travada que se repete a cada partida é pipeline recusado, não shader novo (`perf-ledger.md` 2).
- Dump de compute começa em `0x50` (S15-B7): carregue no endereço gravado.
- A primeira partida de uma build nova compila shaders: compare a segunda.
- Para o `msvc-check` instanciar os gabaritos do cache, passe as unidades do Vulkan com `--all-lines -- <arquivos>`.

O handoff como estava até 2026-11-14 (o diário da seção 1 e as passagens): `history/handoff-planner-record.md`.
