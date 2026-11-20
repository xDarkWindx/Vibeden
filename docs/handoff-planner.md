# Handoff: planejador

Atualizado: 2026-11-17 · `dev` no commit deste handoff · `main` em `85beb24`

A ordem, o que se espera de cada papel, as decisões vigentes e o que foi retirado estão em `plan.md`. Aqui fica só o
que a sessão seguinte do planejador precisa para continuar.

## 1. Agora

- **Um planejador só** (usuário, 2026-11-16): desempenho, command lists, shaders e o caminho ao `main` são deste papel
  (`plan.md` 4; `draw-path-plan.md` 25.2).
- **Leia `performance-roadmap.md` 0 antes de qualquer coisa** (estado e decisão de 2026-11-17). C-3 fechado (27.1);
  a memória de vídeo e a criação de imagens estão encerradas como alavanca de FPS (`keep` medido, `discard` fica).
  Em curso: MD, as leituras de macro que drenam (causas lidas; levantamento de código em `.git/md-survey.md`, não
  versionado). **Nada pedido ao usuário; não peça partida sem motivo novo** (usuário, 2026-11-17).
- Seis commits de PD-1b (`509b3cb2..29fa2f23`) passam do limite de corpo de `docs_check.py --commits`: já no
  remoto, ficam; ao trazer trabalho de subagente, encurte a mensagem no cherry-pick.
- **Temas Qt** (branch `ui/temas-v1`, não é avanço direto do `dev`): 3a, 3b e delta 3.9 aprovados; entrega 3 aprovada (3.21); build
  do Windows em curso (parou 2 vezes, consertado); harness 3.22 com o codador; depois, 3d. Windows: o build pode rodar. Depois: 3c (controle, prévia, 150%, tradução). Windows: o build pode rodar já
  (`windows-pending.md`, "Temas Qt").
- Revisor: os pedidos da caixa dele; nada do desempenho passou por ele (lote no fim).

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
