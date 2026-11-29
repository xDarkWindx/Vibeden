# Handoff: testador

Atualizado: 2026-11-29 · branch `dev` · quem é: o agente na máquina do usuário que roda as partidas pelo servidor de
depuração (`debug-server.md`), sem o usuário na frente. Mede e relata; não decide nem muda código (`AGENTS.md` 2).

## 1. Agora: o piscar do Ocarina com `EDEN_MACRO_COND_POST=2` (`critical-path-study.md` 10.80 a 10.82)
- Você roda só quando o usuário não está no PC, e sem admin. Build do `dev` em `25f6712a` ou depois, `Release`; o título
  da janela tem de mostrar esse commit. **Uma instância só** (com outra aberta, o log não grava e o quadro cai).
- **Cena:** rota `tools/debug-server/routes/oot-flicker-sweep.json` (a mesma de 10.80), o mesmo roteiro nos três braços;
  anote o passo em que pisca (quadro estoura de branco, vegetação some).
- **Três braços, todos `medio`, na mesma sessão:** `medio`; `medio EDEN_MACRO_COND_POST=2`; `medio
  EDEN_POLICY=macro_query_reads=exact`. O overlay mostra a chave no painel da direita (`environment`).
- **Por braço:** pisca ou não (prints dos passos), o `Avg` parado embaixo da sacada depois de assentar, `1% low`,
  `>40 ms/min`, `Threads:`; no braço `=2`, a linha `[MacroCondPost] on, mode 2` e o trecho `macro_cond_post` da linha
  `Render thread`: `recognized` (> 0 esperado), `refused (recognition)`, `drawn (report not landed)`, `ran (report
  landed)`, `mode reads materialized`.
- **Passa** se o braço `=2` não piscar e ficar com o `Avg` a até 1 ms do `medio`. **Pare e diga** se houver queda, ou se
  piscar com `drawn` > 0.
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
