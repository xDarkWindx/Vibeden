# Handoff: testador

Atualizado: 2026-11-27 · branch `dev` · quem é: o agente na máquina do usuário que roda as partidas pelo servidor de
depuração (`debug-server.md`), sem o usuário na frente. Mede e relata; não decide nem muda código (`AGENTS.md` 2).

## 1. Agora: A/B do `flush_clean_on_e` (`critical-path-study.md` 10.60, 10.63, 10.64)
- Você roda só quando o usuário não está no PC, e sem admin: **perfil de CPU e ETL do kernel ficam com o usuário.**
- Build do `dev` em `b4f935e` ou depois, `Release`, `medio`. Ocarina embaixo da sacada (duas partidas por braço,
  alternadas) e FE na praça (duas rodadas): `off` contra `EDEN_POLICY=flush_clean_on_e=on`. Uma partida extra de cada
  jogo com `on` e `native_read_back=trap-early-check`.
- Por braço: quadro, `1% low`, `>40 ms/min`, `Threads:`, `E waited for R` por sítio (`memory flush` é o alvo: 28,2 ms/s no
  Ocarina em 10.52) e a linha `Flush clean on E` (pulados e presos por motivo). No braço com check: `differing` deve dar 0.
- **Pare e diga** se a imagem errar ou o check achar diferença.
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
