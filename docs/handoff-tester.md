# Handoff: testador

Atualizado: 2026-11-27 · branch `dev` · quem é: o agente na máquina do usuário que roda as partidas pelo servidor de
depuração (`debug-server.md`), sem o usuário na frente. Mede e relata; não decide nem muda código (`AGENTS.md` 2).

## 1. Agora: o piscar do Ocarina (`critical-path-study.md` 10.75 a 10.78; linha em `windows-pending.md`)
- Build do `dev` atual, `Release`, `medio`, Ocarina. No ponto da câmera que pisca e embaixo da sacada, uma partida por
  braço: padrão (`stale`, pisca), `EDEN_POLICY=macro_query_reads=exact`, e padrão com `EDEN_MACRO_COND_POST=1`. Diga a
  `gpu_accuracy`.
- Por braço: pisca ou não (a olho, girando a câmera até o ponto), quadro, `1% low`, `>40 ms/min`, `Threads:` (front,
  back, render) e o trecho `macro_cond_post` da linha `Render thread`; a linha `[MacroCondPost]` uma vez.
- **Pare e diga** se o braço com a chave ainda piscar com `postadas` > 0, ou se `target misses` ≠ 0.
- **Mande:** os logs pelo `logs -Push`; o relato no rótulo 10.x livre seguinte do `origin/dev`, só o medido.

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
