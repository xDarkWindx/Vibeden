# Handoff: testador

Atualizado: 2026-11-28 · branch `dev` · quem é: o agente na máquina do usuário que roda as partidas pelo servidor de
depuração (`debug-server.md`), sem o usuário na frente. Mede e relata; não decide nem muda código (`AGENTS.md` 2).

## 1. Agora: o piscar do Ocarina com `EDEN_MACRO_COND_POST` (`critical-path-study.md` 10.75 a 10.79)
- Você roda só quando o usuário não está no PC, e sem admin. Build do `dev` em `2e02a628` ou depois, `Release`; o título
  da janela tem de mostrar esse commit. **Uma instância só** (com outra aberta, o log não grava e o quadro cai).
- **Cena:** rota `ocarina-under-balcony.json` até o `wait_stable`; depois gire a câmera com `input_sequence` e
  `right_stick` (passos de ~20 quadros, mesmo sentido, `screenshot` a cada passo) até dar a volta. O defeito: em certos
  ângulos o quadro estoura de branco (vegetação e terreno somem, o céu e o bloom tomam a tela) e o tempo de quadro cai
  quase pela metade. Anote o passo em que aparece e use o mesmo roteiro nos três braços.
- **Três braços, todos `medio`, na mesma sessão:** `medio`; `medio EDEN_MACRO_COND_POST=1`; `medio
  EDEN_POLICY=macro_query_reads=exact`. O overlay mostra a chave no painel da direita (`environment`).
- **Por braço:** pisca ou não (prints dos passos), o `Avg` do overlay parado embaixo da sacada depois de assentar
  (referência do usuário: `medio` Avg 31,7 ms nessa cena), `1% low`, `>40 ms/min`, `Threads:`, e no braço com a chave o
  trecho `macro_cond_post` da linha `Render thread`: `posted` (> 0 esperado), `refused (recognition)`, `refused (no
  predicate)`, `mode reads materialized`, `render pass breaks`, `target misses` (0 esperado); e as linhas
  `[MacroCondPost]` do começo (qual macro foi `candidate`, qual foi recusada).
- **Passa** se o braço com a chave não piscar e ficar com o `Avg` a até 1 ms do `medio`. **Pare e diga** se `target
  misses` ≠ 0, se houver queda, ou se a chave piscar com `posted` > 0 (aí a suspeita é a comparação na GPU).
- **Mande:** os logs pelo `logs -Push`; o relato no rótulo 10.x livre seguinte do `origin/dev`, só o medido, com os
  prints do passo que pisca em cada braço.

## 2. O que mandar de volta
- **Logs:** `.\vibeden.ps1 logs -Push` e o hash curto que ele imprimir.
- **Relato** no fim de `draw-path-plan.md`, no número seguinte ao último do `origin/dev`: tabela por braço com quadro,
  `1% low`, `>40 ms/min`, brilho (certo ou errado, a olho no `screenshot`), e as linhas `Read back early`,
  `Read back wait`, `Read back`, `Back thread waits: Finish`; o ruído entre as duas partidas do Ocarina; janela de 30 s da cena (`perf_report --from/--to`).
  Só o medido e as ressalvas; leitura, no máximo como hipótese. Uma linha em `history/validation-log.md`.
- **Print:** só se o brilho quebrar, ou se o roteiro parar numa tela inesperada.
- O que faltou nas ferramentas vai para `debug-server.md`, como fez o DS-2.

## 3. Não faça
- Não edite `plan.md`, `handoff-planner.md`, `windows-pending.md`, `inbox/` nem código em `src/`; não tire a linha
  da rodada de `windows-pending.md` (o planejador a tira ao ler).
- Não compare em absoluto partida na sacada (até `52a8d3af`) com partida embaixo dela (desde `191f87a1`).
- Não rode partida sem `medio`; o usuário não quer prints sem necessidade.
- Antes do push: `python3 -I tools/docs-check/docs_check.py --check` e `--commits <base>..HEAD`, lendo a saída.
