# Handoff: testador

Atualizado: 2026-11-26 · branch `dev` · quem é: o agente na máquina do usuário que roda as partidas pelo servidor de
depuração (`debug-server.md`), sem o usuário na frente. Mede e relata; não decide nem muda código (`AGENTS.md` 2).

## 1. Agora: o teto do E2, medido de novo (`critical-path-study.md` 10.27)
- Você roda só quando o usuário não está no PC, e sem admin: **perfil de CPU e ETL do kernel ficam com o usuário.**
- O teto de 9.4 com `diag_skip=draws` não vale: os draws pulados iam emprestados à render (10.27). Build do `dev` em
  `1fe42bf5` ou depois. Ocarina embaixo da sacada, `medio`, dois pares alternados, como em 10.24: padrão contra
  `EDEN_POLICY=diag_skip=draws`; depois um par padrão contra `diag_skip=draws-dispatches`. Imagem preta de propósito.
- Na linha `Back thread` do braço com a sonda, `prepare draw` tem de dar 0, e na `Threads:` o **trabalho** da render cair
  (o giro, ~+36 a +39%, é a render esperando e fica igual ao padrão); se não der, pare e diga.
- Na mesma sessão: `vibeden.ps1 tests` (a suíte, `windows-pending.md`); se não compilar, mande o primeiro erro.
- **Mande:** os logs pelo `logs -Push`; o relato numa subseção nova de `critical-path-study.md`, no rótulo 10.x livre
  seguinte do `origin/dev`: quadro, `1% low`, `Threads:`, `Back thread`, por braço. Sem leitura: ela é do planejador.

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
