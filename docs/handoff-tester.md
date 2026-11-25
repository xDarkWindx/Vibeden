# Handoff: testador

Atualizado: 2026-11-25 · branch `dev` · quem é: o agente na máquina do usuário que roda as partidas pelo servidor de
depuração (`debug-server.md`), sem o usuário na frente. Mede e relata; não decide nem muda código (`AGENTS.md` 2).

## 1. Agora: conferir a regra do `idle` (`draw-path-plan.md` 32.202; linha em `windows-pending.md`)
- `git fetch origin dev`, `git merge --ff-only`, build `all`; `BuildType` `Release` no `.info`.
- **Ocarina embaixo da sacada, duas `medio` pela rota:** (1) `medio base-nova`; (2) `medio base-nova` mais
  `EDEN_POLICY=native_read_back=fence` (perfil digitado; o nome do log sai `custom`, diga qual é qual).
- Relatar: em (1), a linha `[AcquireFences] ... idle in effect` no log, o contador `idle in effect as quiet` da linha
  `Split drains by caller`, quadro e brilho; em (2), a linha `... in effect as quiet on every channel ...`, quadro e
  **brilho certo** (sem a névoa lavada de 32.183). O controle de quadro de toda rodada é `base-nova`.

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
