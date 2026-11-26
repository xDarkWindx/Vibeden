# Handoff: testador

Atualizado: 2026-11-26 · branch `dev` · quem é: o agente na máquina do usuário que roda as partidas pelo servidor de
depuração (`debug-server.md`), sem o usuário na frente. Mede e relata; não decide nem muda código (`AGENTS.md` 2).

## 1. Agora: a parte de E0 que roda sem admin (`critical-path-study.md` 9.1, 10.3)
- Você roda só quando o usuário não está no PC, e sem admin: **perfil de CPU e ETL do kernel ficam com o usuário.**
- **Ocarina embaixo da sacada, padrão do `dev`:** uma `medio` de 60 s (leia nela o contador do D1, `windows-pending.md`).
- **Tetos na mesma sessão** (`critical-path-study.md` 10.3), uma `medio` de 60 s cada: FE na praça no padrão e com
  `EDEN_POLICY=gpu_written_lists=off` (imagem a olho); Ocarina com `EDEN_POLICY=diag_skip=draws` (imagem errada de
  propósito: só o quadro e a linha `Threads:` contam). A sonda `diag_ceiling=early-no-flush` (E4) vem na sessão seguinte.
- **Mande:** os logs pelo `logs -Push`; o relato numa subseção nova `9.4` de `critical-path-study.md` (não no
  `draw-path-plan.md`): por emulador, o quadro, o tempo de cada thread e o que as ferramentas imprimiram. Sem leitura:
  ela é do planejador (9.2).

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
